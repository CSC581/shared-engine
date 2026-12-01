#pragma once

#include "EventManager.hpp"
#include "FrameTime.hpp"
#include "Input.hpp"
#include "World.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>

class GameObject;
class Transform;
class Motion;

namespace ladybug {

constexpr float kArenaWidth = 800.0F;
constexpr float kArenaHeight = 600.0F;
constexpr float kPlayerSize = 24.0F;
constexpr float kEnemySize = 16.0F;
constexpr float kItemSize = 18.0F;
constexpr float kBeamSize = 10.0F;
constexpr float kPlayerSpeed = 220.0F;   // units per game second
constexpr float kSprintFactor = 1.5F;    // Shift multiplier
constexpr float kEnemySpeed = 140.0F;
constexpr float kBeamSpeed = 520.0F;
constexpr double kSpawnInterval = 0.75;  // seconds between enemies
constexpr double kEnemyLifetime = 5.0;   // seconds before an enemy expires
constexpr double kItemInterval = 6.0;    // seconds between items
constexpr double kItemLifetime = 5.0;    // seconds before an item vanishes
constexpr double kBeamLifetime = 0.6;   // about 310 units of range
constexpr double kPowerDuration = 5.0;  // seconds of beams per item
constexpr double kBurstInterval = 0.25; // seconds between rings of 8 beams
// Player + 4 walls + about 7 enemies, 24 beams (3 rings alive) and one
// item, so the pool never fills in play; a full pool skips the spawn
// instead of allocating.
constexpr std::size_t kObjectCapacity = 64;

// The four diagonal chords, registered with Engine::registerChord().
const std::vector<InputChord>& movementChords();

// All game rules, without a window, so tests drive the same code as the game.
// Input arrives through the engine: Input::update() / Input::raiseEvents()
// and the EventManager's dispatch() run before step().
class LadybugDodge {
public:
    // Tests pass autoSpawn = false and place enemies and items themselves.
    LadybugDodge(EventManager& events, std::uint32_t seed, bool autoSpawn = true);
    ~LadybugDodge();

    LadybugDodge(const LadybugDodge&) = delete;
    LadybugDodge& operator=(const LadybugDodge&) = delete;

    // One frame: movement, spawning, then world.update(). Frozen on game over.
    void step(const FrameTime& time);

    // Removes every enemy, beam and item, flushes their pool slots and
    // resets the run.
    void restart();

    // Creates one enemy at (x, y) heading toward (targetX, targetY).
    // Returns false when the object pool is full.
    bool spawnEnemy(float x, float y, float targetX, float targetY);

    // Places the power-up item centred on (x, y). False if one exists or
    // the pool is full.
    bool spawnItem(float x, float y);

    // Shoots 8 beams outward from the ladybug, one per direction. The
    // power-up calls it every kBurstInterval. Returns beams created.
    int fireBurst();

    bool isGameOver() const { return gameOver_; }
    double survivalSeconds() const { return survival_; }
    std::size_t activeEnemies() const { return spawned_ - removed_; }
    std::size_t spawnedEnemies() const { return spawned_; }
    std::size_t removedEnemies() const { return removed_; }
    std::size_t rejectedSpawns() const { return rejected_; }
    std::size_t kills() const { return kills_; }
    // Seconds of power-up left; 0 when none.
    double powerSecondsLeft() const { return powerLeft_; }
    bool hasItem() const { return itemPresent_; }

    const World& world() const { return world_; }
    const Transform& player() const { return *playerTransform_; }
    const Motion& playerMotion() const { return *playerMotion_; }

private:
    void onInput(const Event& event);
    void applyMovement();
    void spawnRandomEnemy();
    void spawnRandomItem();
    // Deactivates and destroys once, however many times it is called in a
    // frame, so a double hit is never counted twice.
    void retire(GameObject& object);
    void addLifetime(GameObject& object, Transform& transform, double lifetime);
    void makeWall(float x, float y, float width, float height);
    void resetPlayer();

    EventManager& events_;
    EventManager::SubscriptionId inputSubscription_ = 0;
    World world_{kObjectCapacity};
    std::mt19937 rng_;
    bool autoSpawn_;

    Transform* playerTransform_ = nullptr;
    Motion* playerMotion_ = nullptr;

    // Which diagonal chords are currently held, set by chord events.
    std::array<bool, 4> chordHeld_{};

    bool gameOver_ = false;
    double survival_ = 0.0;
    double spawnTimer_ = 0.0;
    double itemTimer_ = 0.0;
    bool itemPresent_ = false;
    double powerLeft_ = 0.0;
    double burstTimer_ = 0.0;
    std::size_t spawned_ = 0;
    std::size_t removed_ = 0;
    std::size_t rejected_ = 0;
    std::size_t kills_ = 0;
};

} // namespace ladybug
