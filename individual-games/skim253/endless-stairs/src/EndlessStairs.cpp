#include "EndlessStairs.hpp"

#include "Components.hpp"
#include "Event.hpp"

#include <SDL3/SDL_scancode.h>

#include <algorithm>
#include <string>

namespace stairs {

namespace {

constexpr Color kPlayerColor{250, 200, 60};
constexpr Color kFallenColor{140, 140, 150};
constexpr Color kStairColors[2] = {{120, 80, 50}, {150, 100, 60}};
constexpr float kCameraRate = 12.0F;      // how fast the camera catches up, 1/s
constexpr float kMaxCameraLag = 3.0F;     // stairs; keeps the lag inside the lower margin

} // namespace

const std::vector<InputChord>& climbChords()
{
    static const std::vector<InputChord> chords{
        {"left-climb", {SDL_SCANCODE_A, SDL_SCANCODE_SPACE}},
        {"right-climb", {SDL_SCANCODE_D, SDL_SCANCODE_SPACE}},
    };
    return chords;
}

float EndlessStairs::stairX(int column)
{
    return kScreenWidth / 2.0F + static_cast<float>(column) * kStepX - kStairWidth / 2.0F;
}

float EndlessStairs::stairY(std::int64_t index)
{
    return -static_cast<float>(index) * kStepY;
}

EndlessStairs::EndlessStairs(EventManager& events, std::uint32_t seed)
    : events_(events), rng_(seed)
{
    GameObject& player = world_.create("player");
    playerTransform_ = &player.add<Transform>(0.0F, 0.0F, kPlayerSize, kPlayerSize);
    playerRenderable_ = &player.add<Renderable>(kPlayerColor);
    playerRenderable_->layer = 1;
    player.setActive(true);

    inputSubscription_ = events_.subscribe(Events::Input, [this](const Event& e) { onInput(e); });
    restart();
}

EndlessStairs::~EndlessStairs()
{
    events_.unsubscribe(inputSubscription_);
}

void EndlessStairs::onInput(const Event& event)
{
    if (event.get<std::string>("state") != "pressed") return;

    if (event.get<std::string>("kind") == "chord") {
        const std::string& name = event.get<std::string>("name");
        if (name == "left-climb") input_.leftChord = true;
        if (name == "right-climb") input_.rightChord = true;
        return;
    }

    switch (static_cast<SDL_Scancode>(event.get<std::int64_t>("key"))) {
    case SDL_SCANCODE_SPACE: input_.space = true; break;
    case SDL_SCANCODE_A: input_.left = true; break;
    case SDL_SCANCODE_D: input_.right = true; break;
    case SDL_SCANCODE_R: input_.restart = true; break;
    default: break;
    }
}

void EndlessStairs::step(const FrameTime& time)
{
    const FrameInput in = input_;
    input_ = {};

    if (gameOver_) {
        if (in.restart) restart();
    } else {
        // A or D pressed alone turns the player; both at once keep the facing.
        Facing direction = facing_;
        if (in.left != in.right) direction = in.left ? Facing::Left : Facing::Right;

        // Only a Space press climbs, so holding Space never repeats. A chord
        // completed by that press decides the direction; both chords at once
        // (A + D + Space) keep the facing chosen above.
        if (in.space) {
            if (in.leftChord != in.rightChord) direction = in.leftChord ? Facing::Left : Facing::Right;
            climb(direction);
        } else {
            facing_ = direction;
        }
    }

    const float target = targetCameraY();
    const float blend = std::min(1.0F, static_cast<float>(time.dtSeconds) * kCameraRate);
    cameraY_ += (target - cameraY_) * blend;
    cameraY_ = std::min(cameraY_, target + kMaxCameraLag * kStepY);
}

bool EndlessStairs::climb(Facing facing)
{
    if (gameOver_) return false;
    facing_ = facing;

    const int current = stairs_[static_cast<std::size_t>(playerStair_ - lowestStair())].column;
    const int target = current + static_cast<int>(facing);
    if (target != nextColumn()) {
        gameOver_ = true;
        missColumn_ = target;
        placePlayer();
        return false;
    }

    ++playerStair_;
    updateWindow();
    placePlayer();
    return true;
}

int EndlessStairs::nextColumn() const
{
    return stairs_[static_cast<std::size_t>(playerStair_ + 1 - lowestStair())].column;
}

float EndlessStairs::targetCameraY() const
{
    return stairY(playerStair_) - kPlayerScreenY;
}

void EndlessStairs::restart()
{
    // Return every stair's slot to the World's pool before building again.
    for (const Stair& stair : stairs_) world_.destroy(stair.object);
    world_.flushDestroyed();
    removed_ += stairs_.size();
    stairs_.clear();

    playerStair_ = 0;
    facing_ = Facing::Right;
    gameOver_ = false;
    input_ = {};
    updateWindow();
    placePlayer();
    snapCamera();
}

// Appends the stair above the current top, one column left or right of it.
void EndlessStairs::pushStair()
{
    Stair stair{0, 0, 0};
    if (!stairs_.empty()) {
        const Stair& top = stairs_.back();
        int step = std::bernoulli_distribution(0.5)(rng_) ? 1 : -1;
        if (top.column + step > kMaxColumn || top.column + step < -kMaxColumn) step = -step;
        stair.index = top.index + 1;
        stair.column = top.column + step;
    }

    GameObject& object = world_.create("stair");
    object.add<Transform>(stairX(stair.column), stairY(stair.index), kStairWidth, kStairHeight);
    object.add<Renderable>(kStairColors[stair.index % 2]).layer = 0;
    object.setActive(true);
    stair.object = object.id();

    stairs_.push_back(stair);
    ++created_;
}

// Keeps stairs [player - kKeepBelow, player + kKeepAbove]. Old stairs go
// first, so their slots are free before new stairs take them.
void EndlessStairs::updateWindow()
{
    bool released = false;
    while (!stairs_.empty() && stairs_.front().index < playerStair_ - kKeepBelow) {
        world_.destroy(stairs_.front().object);
        stairs_.pop_front();
        ++removed_;
        released = true;
    }
    if (released) world_.flushDestroyed();

    while (stairs_.empty() || stairs_.back().index < playerStair_ + kKeepAbove) pushStair();
}

void EndlessStairs::placePlayer()
{
    const float inset = (kStairWidth - kPlayerSize) / 2.0F;
    if (gameOver_) {
        // Stepped into the air beside the next stair and dropped a little.
        playerTransform_->x = stairX(missColumn_) + inset;
        playerTransform_->y = stairY(playerStair_ + 1) - kPlayerSize + kStepY / 2.0F;
        playerRenderable_->color = kFallenColor;
        return;
    }
    const int column = stairs_[static_cast<std::size_t>(playerStair_ - lowestStair())].column;
    playerTransform_->x = stairX(column) + inset;
    playerTransform_->y = stairY(playerStair_) - kPlayerSize;
    playerRenderable_->color = kPlayerColor;
}

} // namespace stairs
