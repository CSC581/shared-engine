#pragma once

#include "Collision.hpp"

#include <cstddef>
#include <cstdint>

// Pirate Cannons' numbers and the pure rules behind them: launch velocity,
// the cannonball's flight, the computer's aim, difficulty levels and ammo.
// Free of SDL and of World, so the tests check them directly.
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
constexpr float playerShipX = 60.0F;
constexpr float cpuShipX = width - 60.0F - shipWidth;

// While the computer's ball is in the air you can steer out of its way, as
// far as the sail meter allows, within this stretch of sea.
constexpr float playerMinX = 20.0F;
constexpr float playerMaxX = 200.0F;
constexpr float steerSpeed = 150.0F;

constexpr float islandX = 430.0F;
constexpr float islandY = 300.0F;
constexpr float islandWidth = 100.0F;
constexpr float islandHeight = 120.0F;

// Two kraken tentacles rise and sink on either side of the island.
constexpr float krakenX[2] = {350.0F, 588.0F};
constexpr float krakenWidth = 22.0F;
constexpr float krakenHeight = 170.0F;
// The tentacle's top travels between just under the surface and this high.
constexpr float krakenLowY = seaY - 10.0F;
constexpr float krakenHighY = seaY - 150.0F;
constexpr float krakenSpeed = 55.0F;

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

constexpr int shipHp = 3;
constexpr int roundsToWin = 2;
constexpr float roundBreakSeconds = 3.0F;
constexpr float sinkSeconds = 2.0F;

// The Left + Right + Space chord: a ball that splits in three at its peak.
constexpr int chainShotsPerMatch = 2;
constexpr float chainSpread = 0.18F;

constexpr float cpuThinkSeconds = 1.2F;

constexpr int gulls = 4;

// Every GameObject in a match lives in one pooled World of this many slots.
// Gameplay objects always fit: two ships, the island, the sea, two kraken
// tentacles, a round's gulls plus the last round's still waiting to be
// removed, and a chain shot's ball with the three it splits into.
// Splinters, splashes and feathers are cosmetic and may only use slots
// beyond that reserve.
constexpr std::size_t objectCapacity = 96;
constexpr std::size_t gameplayReserve = 4 + 2 + 2 * gulls + 4;
static_assert(gameplayReserve < objectCapacity, "the pool must hold every gameplay object");

// Collider::layers bits. A cannonball carries them all; nothing else shares
// a bit, so the only collisions reported are the ball's.
constexpr std::uint32_t shipLayer = 1U << 0U;
constexpr std::uint32_t islandLayer = 1U << 1U;
constexpr std::uint32_t seaLayer = 1U << 2U;
constexpr std::uint32_t gullLayer = 1U << 3U;
constexpr std::uint32_t krakenLayer = 1U << 4U;
constexpr std::uint32_t ballLayers = shipLayer | islandLayer | seaLayer | gullLayer | krakenLayer;

enum class Side { Player = 0, Cpu = 1 };

constexpr Side other(Side side) { return side == Side::Player ? Side::Cpu : Side::Player; }
constexpr std::size_t index(Side side) { return static_cast<std::size_t>(side); }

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
    // How far you can steer during each of the computer's shots.
    float sailPerTurn;
    bool kraken;
};

const Difficulty& difficultyFor(Level level);

// Picked with 1, 2 and 3 before a shot. A heavy ball does 2 damage but falls
// faster; a skipper bounces once off the water.
enum class Ammo { Round = 0, Heavy = 1, Skipper = 2 };

struct AmmoStats {
    const char* name;
    float gravity;
    int damage;
};

AmmoStats ammoStats(Ammo ammo);

constexpr int heavyShotsPerRound = 2;
// A skipper keeps this much of its fall speed, upwards, when it bounces.
constexpr float skipBounce = 0.55F;

struct Shot {
    float angle = startAngle;
    float power = startPower;
};

struct Velocity {
    float x = 0.0F;
    float y = 0.0F;
};

// Where each ship starts a round; the computer's ship never moves.
float startShipX(Side side);
Rect shipBounds(Side side);
Rect islandBounds();

// Where a side's cannonball starts: just above its ship at `shipX`, by the
// cannon.
float muzzleX(Side side, float shipX);
float muzzleY();

// The player fires to the right, the computer to the left.
Velocity launchVelocity(Shot shot, Side shooter);

Shot clampShot(Shot shot);

// A cannonball's flight in fixed steps, in the order the World runs it: wind
// (a Behavior), then Gravity, then Motion. It ends where the ball comes down
// to `stopY` or meets the island.
struct Flight {
    float x = 0.0F;
    float y = 0.0F;
    bool hitIsland = false;
};
Flight simulate(float x, float y, Velocity velocity, float wind, float stopY, float dt = frameSeconds);

// The shot from the ship at `shipX` whose ball comes down nearest `targetX`
// at ship height without meeting the island, from a search over angles and
// powers. The kraken moves, so the search leaves it to chance.
Shot aimAt(Side shooter, float shipX, float targetX, float wind);

// How far off the computer aims after `misses` misses in a row.
float aimError(int misses, const Difficulty& difficulty);

// Wind for a turn; `unit` in [0, 1) picks within +-maxWind.
float rollWind(float unit, float maxWind);

} // namespace PirateCannons
