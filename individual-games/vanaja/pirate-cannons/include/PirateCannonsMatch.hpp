#pragma once

#include "ArcadeParts.hpp"
#include "Color.hpp"
#include "Components.hpp"
#include "EventManager.hpp"
#include "FrameTime.hpp"
#include "PirateCannonsRules.hpp"
#include "World.hpp"

#include <array>
#include <cstdint>
#include <random>
#include <vector>

namespace PirateCannons {

// Data only: whose ship this is.
class Ship : public Component {
public:
    explicit Ship(Side side) : side(side) {}

    Side side;
};

// Data only: who fired a cannonball, and whether it splits at its peak.
class Cannonball : public Component {
public:
    Cannonball(Side shooter, bool chain) : shooter(shooter), chain(chain) {}

    Side shooter;
    bool chain;
};

// Data only: which terrain cell this rock block fills.
class Rock : public Component {
public:
    Rock(int column, int row) : column(column), row(row) {}

    int column;
    int row;
};

// One match of Pirate Cannons, against the computer or between two players:
// a pooled World and the gameplay as handlers on an EventManager. SDL-free,
// so tests drive it with a hand-stepped clock.
//
//   CollisionEvent ball + rock or ship -> a blast that knocks out the rocks
//                                         around it; a ship in the blast is
//                                         sunk: DeathEvent {object, cause: "sunk"}
//                  ball + sea          -> a splash
//                  ball + gull         -> the gull is scared off until the
//                                         next round
//   DeathEvent     sunk: a point to the other side; the match ends at
//                  pointsToWin, otherwise SpawnEvent {kind: "round"} after
//                  roundBreakSeconds of game time
//   SpawnEvent     kind "round": new rocks, ships back in place, gulls back
//
// A turn ends once no cannonball is left in the air. A ball is deactivated
// the moment it is spent, so a second CollisionEvent about it in the same
// frame is ignored. Delayed spawns carry the match generation, so one raised
// before a restart is dropped.
class Match {
public:
    enum class State { Title, Aiming, CpuAiming, Flying, RoundOver, MatchOver };
    enum class Outcome { None, Hit, Splash, Blast, Gull, Miss };

    // A blast's place and age, for drawing.
    struct Blast {
        float x;
        float y;
        float age;
    };

    // Subscribes on construction and unsubscribes on destruction, both on the
    // thread that owns `events`, whose clock must count game microseconds.
    // Starts on the title screen.
    Match(EventManager& events, std::uint32_t seed);
    ~Match();

    Match(const Match&) = delete;
    Match& operator=(const Match&) = delete;

    // A new match from round 1. `level` sets the computer, the wind and the
    // room to dodge; two players play at Normal's wind and dodging. The round
    // begins at the next dispatch.
    void start(Mode mode, Level level);
    // The same mode and level again.
    void restart() { start(mode_, level_); }
    // Back to the title screen; nothing moves until start().
    void toTitle();

    // Once per frame on the owning thread, then World::update(). dt is 0
    // while the game is paused.
    void update(const FrameTime& time);

    // Turns the cannon of the side whose turn it is, scaled by dt; only while
    // a player is aiming.
    void adjustAim(float angleAxis, float powerAxis, float dt);
    // -1 left, 0 still, 1 right. Moves the ship under fire, when a player
    // sails it, while the enemy ball is in the air and sail is left.
    void steer(float axis);
    // A player's shot for the side whose turn it is. False when no player is
    // aiming, or when `chain` is asked for with none left.
    bool fire(bool chain);

    World& world() { return world_; }
    const World& world() const { return world_; }
    const Terrain& terrain() const { return terrain_; }

    State state() const { return state_; }
    Mode mode() const { return mode_; }
    Level level() const { return level_; }
    const Difficulty& difficulty() const { return difficultyFor(mode_ == Mode::TwoPlayers ? Level::Normal : level_); }
    // Whether a person plays `side`: always with two players; only the left
    // ship against the computer.
    bool human(Side side) const { return mode_ == Mode::TwoPlayers || side == Side::Left; }
    Side turn() const { return turn_; }
    const Shot& shot(Side side) const { return shots_[index(side)]; }
    float shipX(Side side) const;
    float wind() const { return wind_; }
    int points(Side side) const { return points_[index(side)]; }
    int round() const { return round_; }
    int chainShotsLeft(Side side) const { return chainShotsLeft_[index(side)]; }
    // The ship under fire, while it can steer.
    bool canSteer() const;
    float sailLeft() const { return sail_; }
    int cpuMisses() const { return cpuMisses_; }
    int ballsInFlight() const;
    const std::vector<Blast>& blasts() const { return blasts_; }
    // Whether `side`'s ship is going down after being hit, and how far (0 to 1).
    bool sinking(Side side) const { return sinking_ && side == sunk_; }
    Side sunk() const { return sunk_; }
    float sinkProgress() const { return sinkProgress_; }
    Outcome outcome() const { return outcome_; }
    float outcomeSecondsLeft() const { return outcomeSeconds_; }
    std::uint64_t cosmeticsSkipped() const { return skipped_; }

private:
    void onCollision(const Event& event);
    void onDeath(const Event& event);
    void onSpawn(const Event& event);
    void clearRound();
    void buildRocks();
    void blast(float x, float y, Side shooter);
    void launch(Side shooter, Shot shot, bool chain);
    // `chain` splits at the peak; the pieces it splits into keep its colour.
    void makeBall(Side shooter, float x, float y, Velocity velocity, bool chain, Color color);
    void splitChainShots();
    void cullStray();
    void endTurn();
    // Starts `side`'s turn with fresh wind; the computer plans its shot here.
    void beginTurn(Side side);
    void cpuTurn(float dt);
    void releaseGulls();
    void show(Outcome outcome);
    void burst(float x, float y, Color color, int count, float speed, float seconds);
    // One cosmetic bit, or false (and counted) when only the reserve is left.
    bool spawnBit(float x, float y, float velocityX, float velocityY, Color color, float seconds);
    void remove(GameObject& object);
    float roll() { return unit_(rng_); }

    EventManager& events_;
    World world_{objectCapacity};
    std::vector<EventManager::SubscriptionId> subscriptions_;
    std::mt19937 rng_;
    std::uniform_real_distribution<float> unit_{0.0F, 1.0F};

    // Made once and kept for the whole game.
    std::array<GameObject*, 2> ships_{};
    std::array<Motion*, 2> shipMotion_{};
    // This round's rock blocks, one per solid terrain cell.
    Terrain terrain_;
    std::array<GameObject*, terrainColumns * terrainRows> rocks_{};

    State state_ = State::Title;
    Mode mode_ = Mode::VsComputer;
    Level level_ = Level::Normal;
    std::uint64_t generation_ = 0;
    Side turn_ = Side::Left;
    std::array<Shot, 2> shots_{};
    std::array<int, 2> points_{};
    std::array<int, 2> chainShotsLeft_{{chainShotsPerMatch, chainShotsPerMatch}};
    int round_ = 1;
    float wind_ = 0.0F;
    float steerAxis_ = 0.0F;
    float sail_ = 0.0F;
    float cpuTimer_ = 0.0F;
    // The computer's planned shot, and the aim its cannon swings from.
    Shot cpuPlan_{};
    Shot cpuFrom_{};
    int cpuMisses_ = 0;
    // Whether the shot in the air has sunk the other ship.
    bool shotHit_ = false;
    std::vector<Blast> blasts_;
    bool sinking_ = false;
    Side sunk_ = Side::Left;
    float sinkProgress_ = 0.0F;
    Outcome outcome_ = Outcome::None;
    float outcomeSeconds_ = 0.0F;
    std::uint64_t skipped_ = 0;
};

} // namespace PirateCannons
