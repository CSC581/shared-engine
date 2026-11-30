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

// Data only: who fired a cannonball, with what ammo, whether it splits at its
// peak, and whether a skipper has used its bounce.
class Cannonball : public Component {
public:
    Cannonball(Side shooter, bool chain, Ammo ammo) : shooter(shooter), chain(chain), ammo(ammo) {}

    Side shooter;
    bool chain;
    Ammo ammo;
    bool skipped = false;
};

// One match of Pirate Cannons, you against the computer: a pooled World and
// the gameplay as handlers on an EventManager. SDL-free, so tests drive it
// with a hand-stepped clock.
//
//   CollisionEvent ball + ship    -> damage by ammo; at 0 DeathEvent {object, cause: "sunk"}
//                  ball + sea     -> a skipper bounces once; otherwise spent
//                  ball + island, gull or kraken -> spent (a gull is scared
//                                    off until the next round)
//   DeathEvent     sunk: the round goes to the other side; the match ends
//                  at roundsToWin, otherwise SpawnEvent {kind: "round"}
//                  after roundBreakSeconds of game time
//   SpawnEvent     kind "round": ships repaired and back in place, gulls
//                  back, heavy shots restocked, wind rolled
//
// A turn ends once no cannonball is left in the air. A ball is deactivated
// the moment it is spent, so a second CollisionEvent about it in the same
// frame is ignored. Delayed spawns carry the match generation, so one raised
// before a restart is dropped.
class Match {
public:
    enum class State { Title, Aiming, CpuAiming, Flying, RoundOver, MatchOver };
    enum class Outcome { None, Hit, Splash, Skip, Rocks, Gull, Kraken, Miss };

    // Subscribes on construction and unsubscribes on destruction, both on the
    // thread that owns `events`, whose clock must count game microseconds.
    // Starts on the title screen.
    Match(EventManager& events, std::uint32_t seed);
    ~Match();

    Match(const Match&) = delete;
    Match& operator=(const Match&) = delete;

    // A new match at `level` from round 1. The round begins at the next
    // dispatch.
    void start(Level level);
    // The same level again.
    void restart() { start(level_); }
    // Back to the title screen; nothing moves until start().
    void toTitle();

    // Once per frame on the owning thread, then World::update(). dt is 0
    // while the game is paused.
    void update(const FrameTime& time);

    // Turns the player's cannon, scaled by dt; only while aiming.
    void adjustAim(float angleAxis, float powerAxis, float dt);
    // -1 left, 0 still, 1 right. Moves your ship only while the computer's
    // ball is in the air and sail is left.
    void steer(float axis);
    // The ammo for your next plain shot. False for a heavy shot with none
    // left this round.
    bool selectAmmo(Ammo ammo);
    // The player's shot. False when it is not the player's turn, or when
    // `chain` is asked for with none left. A chain shot uses round ammo.
    bool fire(bool chain);

    World& world() { return world_; }
    const World& world() const { return world_; }

    State state() const { return state_; }
    Level level() const { return level_; }
    const Difficulty& difficulty() const { return difficultyFor(level_); }
    Side turn() const { return turn_; }
    const Shot& shot(Side side) const { return shots_[index(side)]; }
    float shipX(Side side) const;
    float wind() const { return wind_; }
    int hp(Side side) const { return hp_[index(side)]; }
    int roundsWon(Side side) const { return roundsWon_[index(side)]; }
    int round() const { return round_; }
    int chainShotsLeft() const { return chainShotsLeft_; }
    Ammo ammo() const { return ammo_; }
    int heavyShotsLeft() const { return heavyLeft_; }
    bool canSteer() const;
    float sailLeft() const { return sail_; }
    int cpuMisses() const { return cpuMisses_; }
    int ballsInFlight() const;
    // The side whose ship is sinking, and how far (0 to 1); only after a round.
    Side sinking() const { return sinking_; }
    float sinkProgress() const { return sinkProgress_; }
    Outcome outcome() const { return outcome_; }
    float outcomeSecondsLeft() const { return outcomeSeconds_; }
    std::uint64_t cosmeticsSkipped() const { return skipped_; }

private:
    void onCollision(const Event& event);
    void onDeath(const Event& event);
    void onSpawn(const Event& event);
    void clearRound();
    void launch(Side shooter, Shot shot, bool chain, Ammo ammo);
    void makeBall(Side shooter, float x, float y, Velocity velocity, bool chain, Ammo ammo, Color color);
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
    Motion* playerMotion_ = nullptr;
    std::array<GameObject*, 2> kraken_{};

    State state_ = State::Title;
    Level level_ = Level::Normal;
    std::uint64_t generation_ = 0;
    Side turn_ = Side::Player;
    std::array<Shot, 2> shots_{};
    std::array<int, 2> hp_{{shipHp, shipHp}};
    std::array<int, 2> roundsWon_{};
    int round_ = 1;
    float wind_ = 0.0F;
    int chainShotsLeft_ = chainShotsPerMatch;
    Ammo ammo_ = Ammo::Round;
    int heavyLeft_ = heavyShotsPerRound;
    float steerAxis_ = 0.0F;
    float sail_ = 0.0F;
    float cpuTimer_ = 0.0F;
    // The computer's planned shot, and the aim its cannon swings from.
    Shot cpuPlan_{};
    Shot cpuFrom_{};
    int cpuMisses_ = 0;
    // Whether the shot in the air has hit the other ship yet.
    bool shotHit_ = false;
    Side sinking_ = Side::Player;
    float sinkProgress_ = 0.0F;
    Outcome outcome_ = Outcome::None;
    float outcomeSeconds_ = 0.0F;
    std::uint64_t skipped_ = 0;
};

} // namespace PirateCannons
