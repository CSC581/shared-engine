#include "LadybugDodge.hpp"

#include "Components.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace ladybug {

namespace {

// Collider::layers bits. Bugs, beams and items never touch walls, so enemies
// and beams can leave the arena.
constexpr std::uint32_t kLayerBugs = 1U;
constexpr std::uint32_t kLayerWalls = 2U;
constexpr float kWallThickness = 40.0F;
constexpr float kItemMargin = 40.0F;

struct Diagonal {
    float x;
    float y;
};

// Same order as movementChords().
constexpr std::array<Diagonal, 4> kDiagonals{{{1, -1}, {-1, -1}, {1, 1}, {-1, 1}}};

// The 8 beam directions, already normalized.
constexpr float kD = 0.70710678F;
constexpr std::array<Diagonal, 8> kBeamDirections{{
    {0, -1}, {kD, -kD}, {1, 0}, {kD, kD}, {0, 1}, {-kD, kD}, {-1, 0}, {-kD, -kD},
}};

bool outsideArena(const Rect& box)
{
    return box.x > kArenaWidth || box.x + box.width < 0.0F ||
           box.y > kArenaHeight || box.y + box.height < 0.0F;
}

} // namespace

const std::vector<InputChord>& movementChords()
{
    static const std::vector<InputChord> chords{
        {"up-right", {SDL_SCANCODE_W, SDL_SCANCODE_D}},
        {"up-left", {SDL_SCANCODE_W, SDL_SCANCODE_A}},
        {"down-right", {SDL_SCANCODE_S, SDL_SCANCODE_D}},
        {"down-left", {SDL_SCANCODE_S, SDL_SCANCODE_A}},
    };
    return chords;
}

LadybugDodge::LadybugDodge(EventManager& events, std::uint32_t seed, bool autoSpawn)
    : events_(events), rng_(seed), autoSpawn_(autoSpawn)
{
    // Solid walls just outside the screen keep the player in through the
    // engine's collision pass.
    makeWall(-kWallThickness, -kWallThickness, kArenaWidth + 2 * kWallThickness, kWallThickness);
    makeWall(-kWallThickness, kArenaHeight, kArenaWidth + 2 * kWallThickness, kWallThickness);
    makeWall(-kWallThickness, 0.0F, kWallThickness, kArenaHeight);
    makeWall(kArenaWidth, 0.0F, kWallThickness, kArenaHeight);

    GameObject& player = world_.create("player");
    playerTransform_ = &player.add<Transform>(0.0F, 0.0F, kPlayerSize, kPlayerSize);
    playerMotion_ = &player.add<Motion>();
    Collider& collider = player.add<Collider>(Collider::Kind::Solid, kLayerBugs | kLayerWalls);
    // Inactive means already retired this frame (killed by a beam, or taken).
    collider.onEnter = [this](GameObject&, GameObject& other) {
        if (!other.isActive()) return;
        if (other.tag() == "enemy") {
            gameOver_ = true;
        } else if (other.tag() == "item") {
            retire(other);
            powerLeft_ = kPowerDuration; // a second item refreshes the timer
            burstTimer_ = 0.0;           // first ring fires next frame
        }
    };
    player.add<Renderable>(Color{220, 30, 30}).layer = 2;
    resetPlayer();
    player.setActive(true);

    inputSubscription_ = events_.subscribe(Events::Input, [this](const Event& e) { onInput(e); });
}

LadybugDodge::~LadybugDodge()
{
    events_.unsubscribe(inputSubscription_);
}

void LadybugDodge::onInput(const Event& event)
{
    const bool pressed = event.get<std::string>("state") == "pressed";
    if (event.get<std::string>("kind") == "chord") {
        const std::string& name = event.get<std::string>("name");
        const auto& chords = movementChords();
        for (std::size_t i = 0; i < chords.size(); ++i) {
            if (chords[i].name == name) chordHeld_[i] = pressed;
        }
        return;
    }
    if (pressed && gameOver_ && event.get<std::int64_t>("key") == SDL_SCANCODE_R) {
        restart();
    }
}

void LadybugDodge::applyMovement()
{
    // Single keys give one axis each.
    float dx = Input::getAxis(SDL_SCANCODE_A, SDL_SCANCODE_D);
    float dy = Input::getAxis(SDL_SCANCODE_W, SDL_SCANCODE_S);

    // Exactly one held diagonal chord sets the direction. Two at once (W+A+D)
    // fall back to the axes, where opposite keys cancel.
    int held = 0;
    for (std::size_t i = 0; i < chordHeld_.size(); ++i) {
        if (chordHeld_[i]) {
            ++held;
            dx = kDiagonals[i].x;
            dy = kDiagonals[i].y;
        }
    }
    if (held > 1) {
        dx = Input::getAxis(SDL_SCANCODE_A, SDL_SCANCODE_D);
        dy = Input::getAxis(SDL_SCANCODE_W, SDL_SCANCODE_S);
    }

    // Normalize so diagonals are not faster than straight lines.
    const float length = std::sqrt(dx * dx + dy * dy);
    if (length > 0.0F) {
        dx /= length;
        dy /= length;
    }
    const bool sprint = Input::isAnyKeyPressed({SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT});
    const float speed = kPlayerSpeed * (sprint ? kSprintFactor : 1.0F);
    playerMotion_->velocityX = dx * speed;
    playerMotion_->velocityY = dy * speed;
}

void LadybugDodge::step(const FrameTime& time)
{
    if (gameOver_) {
        playerMotion_->velocityX = 0.0F;
        playerMotion_->velocityY = 0.0F;
        return;
    }

    applyMovement();
    survival_ += time.dtSeconds;

    if (autoSpawn_) {
        spawnTimer_ += time.dtSeconds;
        while (spawnTimer_ >= kSpawnInterval) {
            spawnTimer_ -= kSpawnInterval;
            spawnRandomEnemy();
        }
        itemTimer_ += time.dtSeconds;
        if (itemTimer_ >= kItemInterval) {
            itemTimer_ = 0.0;
            spawnRandomItem();
        }
    }

    // Power-up: a ring of 8 beams now and every kBurstInterval until it ends.
    if (powerLeft_ > 0.0) {
        burstTimer_ -= time.dtSeconds;
        while (burstTimer_ <= 0.0) {
            fireBurst();
            burstTimer_ += kBurstInterval;
        }
        powerLeft_ = std::max(0.0, powerLeft_ - time.dtSeconds);
    }

    // Components, collisions (may end the game, kill enemies or take the
    // item), then destroyed objects are removed and their pool slots released.
    world_.update(time);
}

void LadybugDodge::addLifetime(GameObject& object, Transform& transform, double lifetime)
{
    object.add<Behavior>([this, &transform, lifetime, age = 0.0](GameObject& self, const FrameTime& time) mutable {
        age += time.dtSeconds;
        if (age >= lifetime || outsideArena(transform.bounds())) retire(self);
    });
}

bool LadybugDodge::spawnEnemy(float x, float y, float targetX, float targetY)
{
    // Slot from the World's PoolAllocator; null means the pool is full.
    GameObject* enemy = world_.tryCreate("enemy");
    if (enemy == nullptr) {
        ++rejected_;
        return false;
    }

    // Direction is fixed at spawn: straight at the target.
    float dx = targetX - x;
    float dy = targetY - y;
    float length = std::sqrt(dx * dx + dy * dy);
    if (length < 1.0F) {
        dx = kArenaWidth / 2 - x;
        dy = kArenaHeight / 2 - y;
        length = std::max(std::sqrt(dx * dx + dy * dy), 1.0F);
    }

    Transform& transform = enemy->add<Transform>(x - kEnemySize / 2, y - kEnemySize / 2, kEnemySize, kEnemySize);
    enemy->add<Motion>(dx / length * kEnemySpeed, dy / length * kEnemySpeed);
    enemy->add<Collider>(Collider::Kind::Trigger, kLayerBugs);
    enemy->add<Renderable>(Color{35, 25, 20}).layer = 1;
    addLifetime(*enemy, transform, kEnemyLifetime);
    enemy->setActive(true);
    ++spawned_;
    return true;
}

bool LadybugDodge::spawnItem(float x, float y)
{
    if (itemPresent_) return false;
    GameObject* item = world_.tryCreate("item");
    if (item == nullptr) {
        ++rejected_;
        return false;
    }
    Transform& transform = item->add<Transform>(x - kItemSize / 2, y - kItemSize / 2, kItemSize, kItemSize);
    item->add<Collider>(Collider::Kind::Trigger, kLayerBugs);
    item->add<Renderable>(Color{120, 230, 255}).layer = 1;
    addLifetime(*item, transform, kItemLifetime);
    item->setActive(true);
    itemPresent_ = true;
    return true;
}

int LadybugDodge::fireBurst()
{
    if (gameOver_) return 0;
    const float cx = playerTransform_->x + kPlayerSize / 2;
    const float cy = playerTransform_->y + kPlayerSize / 2;
    int fired = 0;
    for (const Diagonal& direction : kBeamDirections) {
        GameObject* beam = world_.tryCreate("beam");
        if (beam == nullptr) {
            ++rejected_;
            continue;
        }
        Transform& transform = beam->add<Transform>(cx - kBeamSize / 2, cy - kBeamSize / 2, kBeamSize, kBeamSize);
        beam->add<Motion>(direction.x * kBeamSpeed, direction.y * kBeamSpeed);
        Collider& collider = beam->add<Collider>(Collider::Kind::Trigger, kLayerBugs);
        collider.onEnter = [this](GameObject& self, GameObject& other) {
            if (!self.isActive() || !other.isActive() || other.tag() != "enemy") return;
            retire(other);
            retire(self);
            ++kills_;
        };
        beam->add<Renderable>(Color{255, 230, 40}).layer = 3;
        addLifetime(*beam, transform, kBeamLifetime);
        beam->setActive(true);
        ++fired;
    }
    return fired;
}

void LadybugDodge::spawnRandomEnemy()
{
    // A random point on a random edge, aimed at the player's centre.
    std::uniform_int_distribution<int> edge(0, 3);
    std::uniform_real_distribution<float> alongX(0.0F, kArenaWidth);
    std::uniform_real_distribution<float> alongY(0.0F, kArenaHeight);
    float x = 0.0F;
    float y = 0.0F;
    switch (edge(rng_)) {
    case 0: x = alongX(rng_); y = 0.0F; break;
    case 1: x = alongX(rng_); y = kArenaHeight; break;
    case 2: x = 0.0F; y = alongY(rng_); break;
    default: x = kArenaWidth; y = alongY(rng_); break;
    }
    spawnEnemy(x, y, playerTransform_->x + kPlayerSize / 2, playerTransform_->y + kPlayerSize / 2);
}

void LadybugDodge::spawnRandomItem()
{
    std::uniform_real_distribution<float> x(kItemMargin, kArenaWidth - kItemMargin);
    std::uniform_real_distribution<float> y(kItemMargin, kArenaHeight - kItemMargin);
    const float itemX = x(rng_);
    spawnItem(itemX, y(rng_));
}

void LadybugDodge::retire(GameObject& object)
{
    if (!object.isActive()) return;
    object.setActive(false);    // stops update, collision and drawing now
    world_.destroy(object.id()); // slot released at flushDestroyed()
    if (object.tag() == "enemy") {
        ++removed_;
    } else if (object.tag() == "item") {
        itemPresent_ = false;
    }
}

void LadybugDodge::restart()
{
    for (const auto& object : world_.objects()) {
        const std::string& tag = object->tag();
        if (tag == "enemy" || tag == "beam" || tag == "item") retire(*object);
    }
    world_.flushDestroyed(); // every slot back in the pool
    resetPlayer();
    gameOver_ = false;
    survival_ = 0.0;
    spawnTimer_ = 0.0;
    itemTimer_ = 0.0;
    powerLeft_ = 0.0;
    burstTimer_ = 0.0;
    kills_ = 0;
}

void LadybugDodge::makeWall(float x, float y, float width, float height)
{
    GameObject& wall = world_.create("wall");
    wall.add<Transform>(x, y, width, height);
    wall.add<Collider>(Collider::Kind::Solid, kLayerWalls);
    wall.setActive(true);
}

void LadybugDodge::resetPlayer()
{
    playerTransform_->x = (kArenaWidth - kPlayerSize) / 2;
    playerTransform_->y = (kArenaHeight - kPlayerSize) / 2;
    playerMotion_->velocityX = 0.0F;
    playerMotion_->velocityY = 0.0F;
}

} // namespace ladybug
