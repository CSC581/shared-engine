#pragma once

#include "EventManager.hpp"
#include "FrameTime.hpp"
#include "Input.hpp"
#include "World.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <random>
#include <vector>

class Transform;
class Renderable;

namespace stairs {

// Screen and stair layout, in design units.
constexpr float kScreenWidth = 480.0F;
constexpr float kScreenHeight = 640.0F;
constexpr float kStepX = 48.0F;            // horizontal distance between stairs
constexpr float kStepY = 40.0F;            // vertical distance between stairs
constexpr float kStairWidth = 64.0F;
constexpr float kStairHeight = 16.0F;
constexpr float kPlayerSize = 28.0F;
constexpr int kMaxColumn = 4;              // stairs stay in columns -4..4
constexpr float kPlayerScreenY = 460.0F;   // player's stair top, lower middle

// Sliding window, in stairs relative to the player's stair.
// 640 / 40 = 16 stairs fit on screen: 4 below the player, 11 above.
constexpr int kVisibleBelow = 4;
constexpr int kVisibleAbove = 11;
constexpr int kMarginBelow = 5;            // kept off screen below
constexpr int kMarginAbove = 8;            // generated off screen above
constexpr int kKeepBelow = kVisibleBelow + kMarginBelow;  // 9
constexpr int kKeepAbove = kVisibleAbove + kMarginAbove;  // 19
// Player stair plus the stairs below and above it.
constexpr std::size_t kMaxRetainedStairs = kKeepBelow + 1 + kKeepAbove;  // 29
// Stairs plus the player object. The World refuses to grow past this.
constexpr std::size_t kObjectCapacity = kMaxRetainedStairs + 1;

// A + Space and D + Space, registered with Engine::registerChord().
const std::vector<InputChord>& climbChords();

enum class Facing { Left = -1, Right = 1 };

// One stair: its index on the staircase, its column, and the World object
// that draws it. The object's slot comes from the World's pool.
struct Stair {
    std::int64_t index;
    int column;
    ObjectId object;
};

// All game rules, without a window, so tests drive the same code as the game.
// Input arrives as engine InputEvents (keys and chords) and is resolved once
// per frame in step(), so one frame performs at most one climb.
class EndlessStairs {
public:
    EndlessStairs(EventManager& events, std::uint32_t seed);
    ~EndlessStairs();

    EndlessStairs(const EndlessStairs&) = delete;
    EndlessStairs& operator=(const EndlessStairs&) = delete;

    // Resolves this frame's input, then eases the camera toward the player.
    void step(const FrameTime& time);

    // Releases every stair and starts a new staircase with the same RNG.
    void restart();

    // Tries one climb in `facing`. Returns true if the next stair was there.
    // The input path calls it; tests call it to climb without keys.
    bool climb(Facing facing);

    bool isGameOver() const { return gameOver_; }
    std::int64_t score() const { return playerStair_; }
    std::int64_t playerStair() const { return playerStair_; }
    Facing facing() const { return facing_; }

    // Column of the stair above the player, the one the next climb needs.
    int nextColumn() const;

    const std::deque<Stair>& stairs() const { return stairs_; }
    std::int64_t lowestStair() const { return stairs_.front().index; }
    std::int64_t highestStair() const { return stairs_.back().index; }
    std::size_t createdStairs() const { return created_; }
    std::size_t removedStairs() const { return removed_; }

    float cameraY() const { return cameraY_; }
    float targetCameraY() const;
    // Snaps the camera to its target, for tests and restart.
    void snapCamera() { cameraY_ = targetCameraY(); }

    const World& world() const { return world_; }
    const Transform& player() const { return *playerTransform_; }

    static float stairX(int column);
    static float stairY(std::int64_t index);

private:
    void onInput(const Event& event);
    void pushStair();
    void updateWindow();
    void placePlayer();

    EventManager& events_;
    EventManager::SubscriptionId inputSubscription_ = 0;
    World world_{kObjectCapacity};
    std::mt19937 rng_;

    std::deque<Stair> stairs_;  // contiguous indices, oldest first
    Transform* playerTransform_ = nullptr;
    Renderable* playerRenderable_ = nullptr;

    // Edges seen in this frame's InputEvents, consumed by step().
    struct FrameInput {
        bool space = false;
        bool left = false;
        bool right = false;
        bool leftChord = false;
        bool rightChord = false;
        bool restart = false;
    } input_;

    std::int64_t playerStair_ = 0;
    Facing facing_ = Facing::Right;
    bool gameOver_ = false;
    int missColumn_ = 0;  // where the player stepped on a wrong move
    float cameraY_ = 0.0F;
    std::size_t created_ = 0;
    std::size_t removed_ = 0;
};

} // namespace stairs
