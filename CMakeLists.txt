cmake_minimum_required(VERSION 3.16)

project(shared-engine LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ZeroMQ (libzmq, C++ sources w/ C ABI) + cppzmq (header-only C++ binding).
# libzmq's own knobs, forced off so vendoring stays quiet and fast.
# NOTE: libzmq's test switch is BUILD_TESTS (generic name, ours is separate);
# it does not read a ZMQ_BUILD_TESTS variable.
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(ENABLE_DRAFTS OFF CACHE BOOL "" FORCE)
set(WITH_PERF_TOOL OFF CACHE BOOL "" FORCE)
set(WITH_DOCS OFF CACHE BOOL "" FORCE)
set(CPPZMQ_BUILD_TESTS OFF CACHE BOOL "" FORCE)

# Order matters: libzmq first so cppzmq sees TARGET libzmq in-tree and skips
# find_package(ZeroMQ) entirely (no system ZeroMQ install required).
add_subdirectory(vendored/libzmq EXCLUDE_FROM_ALL)
add_subdirectory(vendored/cppzmq EXCLUDE_FROM_ALL)

add_subdirectory(vendored/SDL EXCLUDE_FROM_ALL)

# Optional sanitizer for every engine target, e.g. -DENGINE_SANITIZER=thread.
# Set after the vendored libraries so only engine code is instrumented.
set(ENGINE_SANITIZER "" CACHE STRING "Sanitizer for engine targets: thread, address or empty")

if(ENGINE_SANITIZER)
    if(NOT ENGINE_SANITIZER MATCHES "^(thread|address)$")
        message(FATAL_ERROR "ENGINE_SANITIZER must be thread or address")
    endif()

    add_compile_options(-fsanitize=${ENGINE_SANITIZER} -fno-omit-frame-pointer)
    add_link_options(-fsanitize=${ENGINE_SANITIZER})
endif()

# SDL-free time module (clocks, timelines, per-consumer deltas). Its own
# library rather than a folder inside engine-geometry: the rule that it must
# never depend on SDL is then enforced by the link line rather than by care,
# and a headless server can link the clocks on their own.
add_library(engine-time STATIC
    src/RealTimeClock.cpp
    src/Timeline.cpp
    src/DeltaTimer.cpp
)

target_include_directories(engine-time PUBLIC include)

find_package(Threads REQUIRED)
target_link_libraries(engine-time PUBLIC Threads::Threads)

# Queued, SDL-free events shared by local worlds and later networking/replay.
add_library(engine-events STATIC src/EventManager.cpp)
target_include_directories(engine-events PUBLIC include)
target_link_libraries(engine-events PUBLIC engine-time)

# SDL-free frame workers (Section 3): persistent threads that split a game's
# per-frame update, with a barrier so the main thread reads their results
# race-free. Its own library so a test can link it without SDL.
add_library(engine-threads STATIC
    src/FrameWorkers.cpp
)

target_include_directories(engine-threads PUBLIC include)
target_link_libraries(engine-threads PUBLIC Threads::Threads)

# SDL-free networking: protocol, session/state store, the host that puts that
# store on the network (handshake, per-client workers, shutdown), and the
# non-blocking ZeroMQ client adapter. A headless server can link this without
# the window engine.
add_library(network-core STATIC
    src/BinaryNetworkProtocol.cpp
    src/EventCodec.cpp
    src/NetworkProtocol.cpp
    src/SnapshotDelta.cpp
    src/NetworkServer.cpp
    src/NetworkServerHost.cpp
    src/NetworkClient.cpp
    src/WorldStateClient.cpp
)

target_include_directories(network-core PUBLIC include)

# engine-geometry for PathMover::pingPong, the bounce rule the server's moving
# platforms share with the PathMover component.
# engine-events for EventCodec, which encodes Event lists in both formats.
target_link_libraries(network-core PUBLIC engine-time engine-events engine-geometry cppzmq-static)

# SDL-free peer-to-peer module (Section 5): peer protocol and mesh transport.
# A separate library from network-core rather than an addition to it — the two
# speak different protocols, and a peer links the server's client only when it
# wants a shared-world authority, which the hybrid design does.
add_library(peer-core STATIC
    src/PeerProtocol.cpp
    src/PeerSession.cpp
)

target_include_directories(peer-core PUBLIC include)
target_link_libraries(peer-core PUBLIC cppzmq-static Threads::Threads)

# One multiplayer interface over both networking architectures, so a game
# chooses between client-server and peer-to-peer by filling in a config rather
# than by being rewritten. Links both modules because it implements the same
# interface twice, once on each; a game links this instead of either.
add_library(multiplayer STATIC
    src/Multiplayer.cpp
    src/NetworkEventBridge.cpp
    src/NetworkWorldSync.cpp
    src/SendPacer.cpp
)

target_include_directories(multiplayer PUBLIC include)

# engine-geometry for NetworkWorldSync, which mirrors a session into a World.
target_link_libraries(multiplayer PUBLIC network-core peer-core engine-geometry)

# SDL-free pool storage shared by typed allocators and World.
add_library(engine-memory STATIC src/PoolAllocator.cpp)
target_include_directories(engine-memory PUBLIC include)

# SDL-free game object model (GameObject, Component, the built-in components,
# World) and the box geometry it collides with. No SDL on this link line, so a
# headless server and the tests can use the same objects as the clients.
add_library(engine-geometry STATIC
    src/Collision.cpp
    src/GameObject.cpp
    src/Components.cpp
    src/World.cpp
)

target_include_directories(engine-geometry PUBLIC include)

# Components update on a FrameTime, so the clocks come with the object model.
target_link_libraries(engine-geometry PUBLIC engine-time engine-events engine-memory)

# Milestone 4, 1.3: recording frames and events, and playing them back in a
# separate World. SDL-free, so it is tested headless like the object model.
add_library(engine-replay STATIC src/ReplaySystem.cpp)
target_include_directories(engine-replay PUBLIC include)
target_link_libraries(engine-replay PUBLIC engine-geometry)

# SDL-dependent engine core (window, renderer, main loop, input). Publicly
# links engine-geometry and SDL3 so any target linking `engine` gets both
# transitively with a single target_link_libraries call.
add_library(engine STATIC
    src/Engine.cpp
    src/Input.cpp
)

target_include_directories(engine PUBLIC include)
target_link_libraries(engine PUBLIC SDL3::SDL3 engine-geometry engine-threads engine-replay)

enable_testing()

# Milestone 5: typed pool lifetime, World ownership and existing consumers.
add_executable(pool-allocator-tests tests/PoolAllocatorTests.cpp)
target_link_libraries(pool-allocator-tests PRIVATE engine-memory)
add_test(NAME pool-allocator-tests COMMAND pool-allocator-tests)

add_executable(world-memory-tests tests/WorldMemoryTests.cpp)
target_link_libraries(world-memory-tests PRIVATE engine-geometry engine-threads)
add_test(NAME world-memory-tests COMMAND world-memory-tests)

add_executable(memory-integration-tests tests/MemoryIntegrationTests.cpp)
target_link_libraries(memory-integration-tests PRIVATE engine multiplayer)
add_test(NAME memory-integration-tests COMMAND memory-integration-tests)

# The object model: attaching and requiring components, update order, deferred
# destruction, and every Part 2 object built from components in a small level.
# Links engine-threads to check that disjoint tags update on FrameWorkers.
add_executable(object-model-tests tests/ObjectModelTests.cpp)
target_link_libraries(object-model-tests PRIVATE engine-geometry engine-threads)

add_test(NAME object-model-tests COMMAND object-model-tests)

add_executable(input-tests tests/InputTests.cpp)
target_link_libraries(input-tests PRIVATE engine)

add_test(NAME input-tests COMMAND input-tests)

add_executable(event-manager-tests tests/EventManagerTests.cpp)
target_link_libraries(event-manager-tests PRIVATE engine-events engine-geometry)
add_test(NAME event-manager-tests COMMAND event-manager-tests)

add_executable(event-integration-tests tests/EventIntegrationTests.cpp)
target_link_libraries(event-integration-tests PRIVATE engine)
add_test(NAME event-integration-tests COMMAND event-integration-tests)

add_executable(engine-loop-tests tests/EngineLoopTests.cpp)
target_link_libraries(engine-loop-tests PRIVATE engine)
add_test(NAME engine-loop-tests COMMAND engine-loop-tests)

add_executable(replay-tests tests/ReplayTests.cpp)
target_link_libraries(replay-tests PRIVATE engine-replay)
add_test(NAME replay-tests COMMAND replay-tests)

# Milestone 4 Phase 3: event lists in the text format, their validation
# rules, and decoding of truncated and corrupted input.
add_executable(event-codec-tests tests/EventCodecTests.cpp)
target_link_libraries(event-codec-tests PRIVATE network-core)
add_test(NAME event-codec-tests COMMAND event-codec-tests)

# renderWorld() draw order (Renderable::layer), checked on pixels through SDL's
# software renderer, so it needs no window.
add_executable(render-world-tests tests/RenderWorldTests.cpp)
target_link_libraries(render-world-tests PRIVATE engine)

add_test(NAME render-world-tests COMMAND render-world-tests)

add_executable(frame-workers-tests tests/FrameWorkersTests.cpp)
target_link_libraries(frame-workers-tests PRIVATE engine-threads)

add_test(NAME frame-workers-tests COMMAND frame-workers-tests)

add_executable(collision-tests tests/CollisionTests.cpp)
target_link_libraries(collision-tests PRIVATE engine-geometry)

add_test(NAME collision-tests COMMAND collision-tests)

# The whole time story in one binary: Timeline and DeltaTimer semantics, the
# concurrent case, and the seam with the engine: Game's FrameTime overload
# beside the float one, and game objects moving on game time. Links engine
# rather than engine-time because that last group needs the object model and
# Game; engine-time itself still has no SDL on its own link line.
add_executable(timeline-tests tests/TimelineTests.cpp)
target_link_libraries(timeline-tests PRIVATE engine)

add_test(NAME timeline-tests COMMAND timeline-tests)

# Verifies the vendored ZeroMQ import stays wired up. Links cppzmq-static so
# the test binary is self-contained and does not depend on a shared libzmq
# sitting next to it (which Windows, having no rpath, would not find).
add_executable(zmq-smoke-tests tests/ZmqSmokeTests.cpp)
target_link_libraries(zmq-smoke-tests PRIVATE cppzmq-static)

add_test(NAME zmq-smoke-tests COMMAND zmq-smoke-tests)

add_executable(network-tests tests/NetworkTests.cpp)
target_link_libraries(network-tests PRIVATE network-core engine-geometry)

add_test(NAME network-tests COMMAND network-tests)

add_executable(binary-network-protocol-tests tests/BinaryNetworkProtocolTests.cpp)
target_link_libraries(binary-network-protocol-tests PRIVATE network-core)

add_test(NAME binary-network-protocol-tests COMMAND binary-network-protocol-tests)

add_executable(snapshot-delta-tests tests/SnapshotDeltaTests.cpp)
target_link_libraries(snapshot-delta-tests PRIVATE network-core)

add_test(NAME snapshot-delta-tests COMMAND snapshot-delta-tests)

add_executable(snapshot-delta-codec-tests tests/SnapshotDeltaCodecTests.cpp)
target_link_libraries(snapshot-delta-codec-tests PRIVATE network-core)

add_test(NAME snapshot-delta-codec-tests COMMAND snapshot-delta-codec-tests)

# The real NetworkServerHost on loopback: handshake -> private worker, rejoin,
# LEAVE reaping, GET_WORLD without joining, listen mode, and clean shutdown.
add_executable(network-server-host-tests tests/NetworkServerHostTests.cpp)
target_link_libraries(network-server-host-tests PRIVATE network-core)

add_test(NAME network-server-host-tests COMMAND network-server-host-tests)

# Guardrail: individual games reach networking through the engine
# (Multiplayer::Session, NetworkServerHost), never ZeroMQ directly. Copies of
# engine code in a game drift from it the first time the protocol changes.
add_test(NAME no-transport-in-games
    COMMAND ${CMAKE_COMMAND}
    "-DGAMES_DIR=${CMAKE_SOURCE_DIR}/individual-games"
    -P "${CMAKE_SOURCE_DIR}/cmake/CheckNoTransportInGames.cmake")

# Section 5: peer message parsing and a real three-peer TCP mesh.
add_executable(peer-tests tests/PeerTests.cpp)
target_link_libraries(peer-tests PRIVATE peer-core)

add_test(NAME peer-tests COMMAND peer-tests)

# The engine's multiplayer choice: the same game-level sequence of calls run
# against both architectures, so "a game can switch by changing a config" is
# checked rather than asserted.
add_executable(multiplayer-tests tests/MultiplayerTests.cpp)
target_link_libraries(multiplayer-tests PRIVATE multiplayer)

add_test(NAME multiplayer-tests COMMAND multiplayer-tests)

# Part 1B, client side: a session mirrored into a World. Players and platforms
# appear, follow the session and leave the scene when it stops reporting them.
add_executable(network-world-sync-tests tests/NetworkWorldSyncTests.cpp)
target_link_libraries(network-world-sync-tests PRIVATE multiplayer)

add_test(NAME network-world-sync-tests COMMAND network-world-sync-tests)

# Milestone 4, 1.2: events relayed through the server. Acceptance, acks,
# outboxes and resume on a ManualClock; text clients exchanging events beside
# binary and property-delta clients that carry none, on a real host; and the bridge between a session and an EventManager.
add_executable(network-event-tests tests/NetworkEventTests.cpp)
target_link_libraries(network-event-tests PRIVATE multiplayer engine-replay)

add_test(NAME network-event-tests COMMAND network-event-tests)

# Dear ImGui, for the timeline sandbox and nothing else. Fetched rather than
# vendored as a submodule: it is a development tool for one target, not a
# dependency of the engine or of any game, and the engine library must never
# link it. ImGui ships no CMakeLists of its own, so the static library is
# declared here from its sources.
include(FetchContent)

FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.92.9
    GIT_SHALLOW TRUE
)

FetchContent_MakeAvailable(imgui)

add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdlrenderer3.cpp
)

target_include_directories(imgui PUBLIC
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends
)

# The same SDL3 target the engine uses: never a second copy of SDL.
target_link_libraries(imgui PUBLIC SDL3::SDL3)

# Interactive bench for the time module. Implements Game like any other game,
# with no privileged access to the engine.
add_executable(timeline-sandbox sandbox/TimelineSandbox.cpp)
target_link_libraries(timeline-sandbox PRIVATE engine imgui)

# Moodle ThreadExample (Project 2 Section 3 baseline): mutex + condition_variable
# + join, with no engine/SDL. Source kept under sandbox/ so docs/ stays reference.
add_executable(thread-example sandbox/ThreadExampleMain.cpp)
target_link_libraries(thread-example PRIVATE Threads::Threads)

# Section 3 M3/M4: Game loop with platform vs character worker threads
# (M3 spawn+join evolved into M4 persistent threads + CV barrier).
add_executable(thread-loop-sandbox sandbox/ThreadLoopSandbox.cpp)
target_link_libraries(thread-loop-sandbox PRIVATE engine Threads::Threads)

# Standalone Section 2 proof. These do not modify or build into any person's
# individual game: the server is headless and the client is a small SDL demo.
add_executable(network-server sandbox/NetworkServerMain.cpp)
target_include_directories(network-server PRIVATE sandbox)
target_link_libraries(network-server PRIVATE network-core Threads::Threads)

add_executable(network-client sandbox/NetworkClientDemo.cpp)
target_link_libraries(network-client PRIVATE engine network-core)

# The engine's multiplayer choice, demonstrated: one game, one --mode flag,
# either architecture. Links `multiplayer` and neither networking module
# directly, which is the point being made.
add_executable(multiplayer-demo sandbox/MultiplayerDemo.cpp)
target_link_libraries(multiplayer-demo PRIVATE engine multiplayer)

# Milestone 4 Phase 2: the four required events and a chord, all through
# engine.events().
add_executable(events-demo sandbox/EventsDemo.cpp)
target_link_libraries(events-demo PRIVATE engine)

add_executable(memory-demo sandbox/MemoryDemo.cpp)
target_link_libraries(memory-demo PRIVATE engine)
add_test(NAME memory-demo-smoke COMMAND memory-demo --smoke)
set_tests_properties(memory-demo-smoke PROPERTIES
    ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_RENDER_DRIVER=software"
    TIMEOUT 10
)

# Milestone 4 Phase 5: record, play back at 0.5x/1x/2x and return, all through
# replay events, in a level whose camera scrolls.
add_executable(replay-demo sandbox/ReplayDemo.cpp)
target_link_libraries(replay-demo PRIVATE engine)

# Headless Part 1C comparison. It uses the production client, host, ZeroMQ
# transport and moving-platform world; no SDL or synthetic codec loop stands
# in for the real stack.
add_executable(network-performance-benchmark benchmarks/NetworkPerformanceBenchmark.cpp)
target_link_libraries(network-performance-benchmark PRIVATE network-core Threads::Threads)

add_test(
    NAME network-performance-benchmark-quick
    COMMAND network-performance-benchmark --quick
    --runs ${CMAKE_CURRENT_BINARY_DIR}/performance-quick-runs.csv
    --latency ${CMAKE_CURRENT_BINARY_DIR}/performance-quick-latency.csv
)
set_tests_properties(network-performance-benchmark-quick PROPERTIES TIMEOUT 60)

add_test(
    NAME network-performance-benchmark-mixed-quick
    COMMAND network-performance-benchmark --quick --mixed
    --runs ${CMAKE_CURRENT_BINARY_DIR}/performance-mixed-quick-runs.csv
    --latency ${CMAKE_CURRENT_BINARY_DIR}/performance-mixed-quick-latency.csv
)
set_tests_properties(network-performance-benchmark-mixed-quick PROPERTIES TIMEOUT 60)

add_test(
    NAME network-performance-benchmark-snapshot-delivery-quick
    COMMAND network-performance-benchmark --quick --snapshot-delivery
    --runs ${CMAKE_CURRENT_BINARY_DIR}/performance-snapshot-delivery-quick-runs.csv
    --latency ${CMAKE_CURRENT_BINARY_DIR}/performance-snapshot-delivery-quick-latency.csv
)
set_tests_properties(network-performance-benchmark-snapshot-delivery-quick PROPERTIES TIMEOUT 60)

# Optional headless diagnostics for the object model, worker scheduler, codecs
# and public multiplayer interface. They are not substitutes for the required
# network-format experiment. Quick mode is only a correctness/smoke check.
add_executable(collision-benchmark benchmarks/CollisionBenchmark.cpp)
target_link_libraries(collision-benchmark PRIVATE engine-geometry)

add_executable(component-update-benchmark benchmarks/ComponentUpdateBenchmark.cpp)
target_link_libraries(component-update-benchmark PRIVATE engine-geometry)

add_executable(frame-workers-benchmark benchmarks/FrameWorkersBenchmark.cpp)
target_link_libraries(frame-workers-benchmark PRIVATE engine-geometry engine-threads)

add_executable(codec-benchmark benchmarks/CodecBenchmark.cpp)
target_link_libraries(codec-benchmark PRIVATE network-core)

add_executable(multiplayer-mode-benchmark benchmarks/MultiplayerModeBenchmark.cpp)
target_link_libraries(multiplayer-mode-benchmark PRIVATE multiplayer)

add_executable(snapshot-strategy-benchmark benchmarks/SnapshotStrategyBenchmark.cpp)
target_link_libraries(snapshot-strategy-benchmark PRIVATE network-core)

foreach(benchmark_name IN ITEMS collision component-update frame-workers codec multiplayer-mode snapshot-strategy)
    add_test(
        NAME ${benchmark_name}-benchmark-quick
        COMMAND ${benchmark_name}-benchmark --quick
        --runs ${CMAKE_CURRENT_BINARY_DIR}/${benchmark_name}-quick-runs.csv
        --summary ${CMAKE_CURRENT_BINARY_DIR}/${benchmark_name}-quick-summary.csv
    )
    set_tests_properties(${benchmark_name}-benchmark-quick PROPERTIES TIMEOUT 60)
endforeach()

add_subdirectory(individual-games/harsha/frostbrew-duel)
add_subdirectory(individual-games/harsha/neon-siege)

# Apex Ascent executable (gameplay + game-local animation module).
add_executable(apex-ascent
    individual-games/harsha/src/apexAscent.cpp
    individual-games/harsha/src/ApexComponents.cpp
    individual-games/harsha/src/ApexGame.cpp
    individual-games/harsha/src/ApexGameRender.cpp
    individual-games/harsha/src/ApexLevel.cpp
    individual-games/harsha/src/ApexOptions.cpp
    individual-games/harsha/src/ApexPresence.cpp
    individual-games/harsha/src/animation/PlayerAnimation.cpp
)
target_include_directories(apex-ascent PRIVATE individual-games/harsha/include)
target_link_libraries(apex-ascent PRIVATE engine multiplayer)

# Headless Apex world server (tower coords). Separate from sandbox network-server.
add_executable(apex-network-server individual-games/harsha/src/ApexNetworkServerMain.cpp)
target_include_directories(apex-network-server PRIVATE individual-games/harsha/include)
target_link_libraries(apex-network-server PRIVATE network-core Threads::Threads)

# Golf executable. Also builds standalone through
# individual-games/skim253/build.sh, which predates this target; the target
# exists so a clean configure covers this game like every other one.
add_executable(golf-game individual-games/skim253/main.cpp)
target_link_libraries(golf-game PRIVATE engine)

# Pokemon Hunt (Milestone 2): each client is a Pokemon, the headless server
# owns the monster.
add_executable(pokemon-hunt individual-games/skim253/pokemon-hunt/PokemonHunt.cpp)
target_link_libraries(pokemon-hunt PRIVATE engine multiplayer)
add_custom_command(TARGET pokemon-hunt POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
    ${CMAKE_SOURCE_DIR}/individual-games/skim253/pokemon-hunt/media
    $<TARGET_FILE_DIR:pokemon-hunt>/media/pokemon-hunt
    COMMENT "Copying Pokemon Hunt sprites next to pokemon-hunt"
)

add_executable(pokemon-hunt-server individual-games/skim253/pokemon-hunt/PokemonHuntServer.cpp)
target_link_libraries(pokemon-hunt-server PRIVATE multiplayer engine-geometry Threads::Threads)

add_executable(pokemon-hunt-tests individual-games/skim253/pokemon-hunt/tests/PokemonHuntTests.cpp)
target_include_directories(pokemon-hunt-tests PRIVATE individual-games/skim253/pokemon-hunt)
target_link_libraries(pokemon-hunt-tests PRIVATE engine multiplayer)
add_test(NAME pokemon-hunt-tests COMMAND pokemon-hunt-tests)
add_executable(pokemon-hunt-network-tests individual-games/skim253/pokemon-hunt/tests/PokemonHuntNetworkTests.cpp)
target_include_directories(pokemon-hunt-network-tests PRIVATE individual-games/skim253/pokemon-hunt)
target_link_libraries(pokemon-hunt-network-tests PRIVATE multiplayer engine-geometry)
add_test(NAME pokemon-hunt-network-tests COMMAND pokemon-hunt-network-tests)

# Ladybug Dodge (Milestone 5): single-player dodge game.
add_library(ladybug-dodge-rules STATIC individual-games/skim253/ladybug-dodge/LadybugDodge.cpp)
target_include_directories(ladybug-dodge-rules PUBLIC individual-games/skim253/ladybug-dodge)
target_link_libraries(ladybug-dodge-rules PUBLIC engine)

add_executable(ladybug-dodge individual-games/skim253/ladybug-dodge/main.cpp)
target_link_libraries(ladybug-dodge PRIVATE ladybug-dodge-rules)

# Endless Stairs (Milestone 5): single-player stair climber.
set(ENDLESS_STAIRS_DIR individual-games/skim253/endless-stairs)
add_library(endless-stairs-rules STATIC ${ENDLESS_STAIRS_DIR}/src/EndlessStairs.cpp)
target_include_directories(endless-stairs-rules PUBLIC ${ENDLESS_STAIRS_DIR}/src)
target_link_libraries(endless-stairs-rules PUBLIC engine)

add_executable(endless-stairs ${ENDLESS_STAIRS_DIR}/src/main.cpp)
target_link_libraries(endless-stairs PRIVATE endless-stairs-rules)

# Runtime art next to the binary so SDL_GetBasePath() + "media/apex-ascent/"
# works regardless of the caller's working directory.
add_custom_command(TARGET apex-ascent POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory
    $<TARGET_FILE_DIR:apex-ascent>/media/apex-ascent
    COMMAND ${CMAKE_COMMAND} -E copy_directory
    ${CMAKE_SOURCE_DIR}/individual-games/harsha/media/Spritesheets/Spritesheets
    $<TARGET_FILE_DIR:apex-ascent>/media/apex-ascent
    COMMENT "Copying Apex Ascent player sprites next to apex-ascent"
)

# Starfall Salvage's cooperative Project 2 iteration. The server is headless
# and owns this game's shuttle and drone paths.
add_library(starfall-salvage-rules STATIC
    individual-games/vanaja/src/StarfallSalvageRules.cpp
    individual-games/vanaja/src/StarfallSalvageLevel.cpp
)
target_include_directories(starfall-salvage-rules PUBLIC
    individual-games/vanaja/include
)
target_link_libraries(starfall-salvage-rules PUBLIC engine-geometry)

add_executable(starfall-salvage
    individual-games/vanaja/src/starfallSalvage.cpp
    individual-games/vanaja/src/StarfallSalvageGame.cpp
)
target_link_libraries(starfall-salvage PRIVATE engine multiplayer starfall-salvage-rules)

add_executable(starfall-salvage-server
    individual-games/vanaja/src/StarfallSalvageServer.cpp
)
target_link_libraries(starfall-salvage-server PRIVATE network-core)
target_include_directories(starfall-salvage-server PRIVATE
    individual-games/vanaja/include
)

add_executable(starfall-salvage-tests
    individual-games/vanaja/tests/StarfallSalvageTests.cpp
)
target_link_libraries(starfall-salvage-tests PRIVATE starfall-salvage-rules multiplayer)
add_test(NAME starfall-salvage-tests COMMAND starfall-salvage-tests)

# What Vanaja's Milestone 5 games share: SDL-free parts (a lifetime component,
# the cosmetic pool check and frame pacing, header-only) and drawing helpers.
add_library(vanaja-arcade STATIC
    individual-games/vanaja/common/src/ArcadeDraw.cpp
)
target_include_directories(vanaja-arcade PUBLIC individual-games/vanaja/common/include)
target_link_libraries(vanaja-arcade PUBLIC engine)

# Garden Defense, a Space Invaders game for Milestone 5. Its match runs in a
# pooled World, so the rules library is SDL-free and tested headless.
add_library(garden-defense-rules STATIC
    individual-games/vanaja/garden-defense/src/GardenDefenseRules.cpp
    individual-games/vanaja/garden-defense/src/GardenDefenseMatch.cpp
)
target_include_directories(garden-defense-rules PUBLIC
    individual-games/vanaja/garden-defense/include
    individual-games/vanaja/common/include
)
target_link_libraries(garden-defense-rules PUBLIC engine-geometry)

add_executable(garden-defense
    individual-games/vanaja/garden-defense/src/gardenDefense.cpp
    individual-games/vanaja/garden-defense/src/GardenDefenseGame.cpp
)
target_link_libraries(garden-defense PRIVATE vanaja-arcade garden-defense-rules)

add_executable(garden-defense-tests
    individual-games/vanaja/garden-defense/tests/GardenDefenseTests.cpp
)
target_link_libraries(garden-defense-tests PRIVATE garden-defense-rules)
add_test(NAME garden-defense-tests COMMAND garden-defense-tests)

# Pirate Cannons, a Gorillas game against the computer for Milestone 5. Its
# match also runs in a pooled World, with the same SDL-free split.
add_library(pirate-cannons-rules STATIC
    individual-games/vanaja/pirate-cannons/src/PirateCannonsRules.cpp
    individual-games/vanaja/pirate-cannons/src/PirateCannonsMatch.cpp
)
target_include_directories(pirate-cannons-rules PUBLIC
    individual-games/vanaja/pirate-cannons/include
    individual-games/vanaja/common/include
)
target_link_libraries(pirate-cannons-rules PUBLIC engine-geometry)

add_executable(pirate-cannons
    individual-games/vanaja/pirate-cannons/src/pirateCannons.cpp
    individual-games/vanaja/pirate-cannons/src/PirateCannonsGame.cpp
)
target_link_libraries(pirate-cannons PRIVATE vanaja-arcade pirate-cannons-rules)

add_executable(pirate-cannons-tests
    individual-games/vanaja/pirate-cannons/tests/PirateCannonsTests.cpp
)
target_link_libraries(pirate-cannons-tests PRIVATE pirate-cannons-rules)
add_test(NAME pirate-cannons-tests COMMAND pirate-cannons-tests)
