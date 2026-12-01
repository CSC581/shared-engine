#pragma once

#include "Collision.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

// Pirate Cannons' numbers and the pure rules behind them: launch velocity,
// the rock terrain that cannonballs blast apart, the cannonball's flight, the
// computer's aim and the difficulty levels. Free of SDL and of World, so the
// tests check them directly.
namespace PirateCannons {

constexpr int width = 960;
constexpr int height = 540;

// The loop runs at 125 Hz: an 8 ms frame is a whole number of nanoseconds.
constexpr std::int64_t loopHz = 125;
constexpr float frameSeconds = 1.0F / static_cast<float>(loopHz);

constexpr float seaY = 420.0F;
constexpr float gravity = 400.0F;

constexpr float shipWidth = 90.0F;
constexpr float shipHeight = 40.0F;
constexpr float shipY = seaY - 36.0F;

// The two ships, left and right. With one player, the right ship is the
// computer's.
enum class Side { Left = 0, Right = 1 };

constexpr Side other(Side side) { return side == Side::Left ? Side::Right : Side::Left; }
constexpr std::size_t index(Side side) { return static_cast<std::size_t>(side); }

// Each ship starts a round here, and can steer within its own stretch of sea
// to dodge a cannonball that is on its way.
constexpr float leftShipX = 60.0F;
constexpr float rightShipX = width - 60.0F - shipWidth;
constexpr float leftLaneMin = 20.0F;
constexpr float leftLaneMax = 170.0F;
constexpr float rightLaneMin = 700.0F;
constexpr float rightLaneMax = width - 20.0F - shipWidth;
constexpr float steerSpeed = 150.0F;

// The rocks between the ships: a grid of cells, each a block that a
// cannonball's blast can knock out. Row 0 sits on the sea.
constexpr float cellSize = 20.0F;
constexpr float terrainLeft = 280.0F;
constexpr int terrainColumns = 20;
constexpr int terrainRows = 9;
constexpr float blastRadius = 32.0F;

constexpr float ballSize = 10.0F;

// Aim, in degrees above the horizon towards the other ship, and launch speed.
constexpr float minAngle = 10.0F;
constexpr float maxAngle = 80.0F;
constexpr float minPower = 200.0F;
constexpr float maxPower = 700.0F;
constexpr float startAngle = 45.0F;
constexpr float startPower = 450.0F;
// Per second while Up/Down or Left/Right is held.
constexpr float angleRate = 45.0F;
constexpr float powerRate = 180.0F;

// One hit sinks a ship and scores a point; the first to this many wins.
constexpr int pointsToWin = 3;
constexpr float roundBreakSeconds = 3.0F;
constexpr float sinkSeconds = 2.0F;

// The Left + Right + Space chord: a ball that splits in three at its peak,
// twice per match for each side. All three keys must go down within this
// many real milliseconds of each other; the engine checks it (registerChord).
constexpr int chainShotsPerMatch = 2;
constexpr std::uint64_t chainShotWindowMs = 200;
constexpr float chainSpread = 0.18F;

constexpr float cpuThinkSeconds = 1.2F;

constexpr int gulls = 4;

// Every GameObject in a match lives in one pooled World of this many slots.
// Gameplay objects always fit: a full grid of rocks, two ships, the sea, a
// round's gulls plus the last round's still waiting to be removed, and a
// chain shot's ball with the three it splits into. Splinters, splashes and
// rock chips are cosmetic and may only use slots beyond that reserve.
constexpr std::size_t objectCapacity = 256;
constexpr std::size_t gameplayReserve = terrainColumns * terrainRows + 3 + 2 * gulls + 4;
static_assert(gameplayReserve < objectCapacity, "the pool must hold every gameplay object");

// Collider::layers bits. A cannonball carries them all; nothing else shares
// a bit, so the only collisions reported are the ball's.
constexpr std::uint32_t shipLayer = 1U << 0U;
constexpr std::uint32_t rockLayer = 1U << 1U;
constexpr std::uint32_t seaLayer = 1U << 2U;
constexpr std::uint32_t gullLayer = 1U << 3U;
constexpr std::uint32_t ballLayers = shipLayer | rockLayer | seaLayer | gullLayer;

// Against the computer or another player on the same keyboard.
enum class Mode { VsComputer, TwoPlayers };

// Chosen on the start screen. The computer aims at your ship plus an error
// that starts at `startError` and shrinks by `errorShrink` with every miss,
// never below `minError`.
enum class Level { Easy = 0, Normal = 1, Hard = 2 };
constexpr int levels = 3;

struct Difficulty {
    const char* name;
    const char* blurb;
    float startError;
    float errorShrink;
    float minError;
    float maxWind;
    // How far a ship can steer while each enemy cannonball is in the air.
    float sailPerTurn;
};

const Difficulty& difficultyFor(Level level);

struct Shot {
    float angle = startAngle;
    float power = startPower;
};

struct Velocity {
    float x = 0.0F;
    float y = 0.0F;
};

float startShipX(Side side);
float laneMin(Side side);
float laneMax(Side side);

// Where a side's cannonball starts: just above its ship at `shipX`, by the
// cannon.
float muzzleX(Side side, float shipX);
float muzzleY();

// The left ship fires to the right, the right ship to the left.
Velocity launchVelocity(Shot shot, Side shooter);

Shot clampShot(Shot shot);

// The rocks as a grid of solid cells. generate() builds a new layout for
// each round: an island in the middle, lower sea stacks to either side and
// a few gaps of open water.
class Terrain {
public:
    static Terrain generate(std::uint32_t seed);

    bool solid(int column, int row) const;
    void set(int column, int row, bool solid);
    int count() const;
    Rect cellBounds(int column, int row) const;
    // Whether any corner of `box` is inside a solid cell.
    bool overlaps(const Rect& box) const;
    // Clears every solid cell whose centre is within `radius` of (x, y) and
    // returns them as (column, row).
    std::vector<std::pair<int, int>> carve(float x, float y, float radius);

private:
    bool solidAt(float x, float y) const;

    std::array<bool, terrainColumns * terrainRows> cells_{};
};

// A cannonball's flight in fixed steps, in the order the World runs it: wind
// (a Behavior), then Gravity, then Motion. It ends where the ball comes down
// to `stopY` or meets a rock.
struct Flight {
    float x = 0.0F;
    float y = 0.0F;
    bool hitRock = false;
};
Flight simulate(float x, float y, Velocity velocity, float wind, float stopY, const Terrain& terrain,
                float dt = frameSeconds);

// The shot from the ship at `shipX` whose ball comes down nearest `targetX`
// at ship height without meeting a rock, from a search over angles and
// powers. When every shot meets a rock, the one whose blast lands nearest
// `targetX`, which digs a way through for later.
Shot aimAt(Side shooter, float shipX, float targetX, float wind, const Terrain& terrain);

// How far off the computer aims after `misses` misses in a row.
float aimError(int misses, const Difficulty& difficulty);

// Wind for a turn; `unit` in [0, 1) picks within +-maxWind.
float rollWind(float unit, float maxWind);

} // namespace PirateCannons
