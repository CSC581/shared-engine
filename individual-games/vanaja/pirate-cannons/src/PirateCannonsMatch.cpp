#include "PirateCannonsMatch.hpp"

#include "TimeUnits.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace PirateCannons {

namespace {

constexpr Color ballColor{30, 30, 35};
constexpr Color chainBallColor{70, 70, 90};
constexpr Color woodColor{150, 100, 60};
constexpr Color rockColor{140, 132, 120};
constexpr Color spray{205, 232, 255};
constexpr Color featherColor{245, 245, 245};
constexpr float outcomeSeconds = 1.2F;
constexpr float blastSeconds = 0.5F;
// A blast this close to a hull sinks it: a little inside the blast itself,
// so a near miss on the rocks beside a ship does not count.
constexpr float sinkingReach = blastRadius * 0.75F;
constexpr int sinkingBits = 90;
constexpr float twoPi = 6.2831853F;

std::int64_t ticsFor(float seconds)
{
    return static_cast<std::int64_t>(static_cast<double>(seconds) * kGameTicsPerSecond);
}

// The gulls' flight paths: two back and forth, two circling over the rocks.
struct GullPath {
    bool circular;
    PathMover::Linear linear;
    PathMover::Circular circle;
    float speed;
};

constexpr GullPath gullPaths[gulls] = {
    {false, {300.0F, 150.0F, 640.0F, 150.0F}, {}, 90.0F},
    {false, {650.0F, 205.0F, 310.0F, 205.0F}, {}, 70.0F},
    {true, {}, {455.0F, 170.0F, 55.0F}, 80.0F},
    {true, {}, {470.0F, 95.0F, 80.0F}, 60.0F},
};

// Distance from (x, y) to the nearest point of `box`.
float distanceTo(const Rect& box, float x, float y)
{
    const float dx = x - std::clamp(x, box.x, box.x + box.width);
    const float dy = y - std::clamp(y, box.y, box.y + box.height);
    return std::sqrt(dx * dx + dy * dy);
}

} // namespace

Match::Match(EventManager& events, std::uint32_t seed)
    : events_(events), rng_(seed)
{
    world_.setEventManager(&events_);

    // Ships first: a ball touching a ship and the sea in one frame reports
    // the ship first, so a hit at the waterline counts. Each can steer.
    for (const Side side : {Side::Left, Side::Right}) {
        GameObject& ship = world_.create("ship");
        ship.add<Transform>(startShipX(side), shipY, shipWidth, shipHeight);
        ship.add<Ship>(side);
        shipMotion_[index(side)] = &ship.add<Motion>();
        ship.add<Collider>(Collider::Kind::Trigger, shipLayer);
        ship.setActive(true);
        ships_[index(side)] = &ship;
    }

    // The sea is a hidden trigger; the game draws it.
    GameObject& sea = world_.create("sea");
    sea.add<Transform>(0.0F, seaY, static_cast<float>(width), height - seaY);
    sea.add<Collider>(Collider::Kind::Trigger, seaLayer);
    sea.setActive(true);

    subscriptions_.push_back(events_.subscribe(Events::Collision, [this](const Event& event) { onCollision(event); }));
    subscriptions_.push_back(events_.subscribe(Events::Death, [this](const Event& event) { onDeath(event); }));
    subscriptions_.push_back(events_.subscribe(Events::Spawn, [this](const Event& event) { onSpawn(event); }));
    toTitle();
}

Match::~Match()
{
    for (const EventManager::SubscriptionId id : subscriptions_) {
        events_.unsubscribe(id);
    }
}

void Match::start(Mode mode, Level level)
{
    mode_ = mode;
    level_ = level;
    clearRound();

    state_ = State::RoundOver;
    points_ = {{0, 0}};
    shots_ = {};
    chainShotsLeft_ = {{chainShotsPerMatch, chainShotsPerMatch}};
    outcome_ = Outcome::None;
    outcomeSeconds_ = 0.0F;
    skipped_ = 0;

    Event round(Events::Spawn);
    round.set("kind", "round").set("round", 1).set("generation", static_cast<std::int64_t>(generation_));
    round.priority = EventPriority::High;
    events_.raise(std::move(round));
}

// The title screen shows a calm sea with a fresh set of rocks behind it.
void Match::toTitle()
{
    clearRound();
    terrain_ = Terrain::generate(static_cast<std::uint32_t>(rng_()));
    buildRocks();
    state_ = State::Title;
    points_ = {{0, 0}};
    sinkProgress_ = 0.0F;
    outcome_ = Outcome::None;
    outcomeSeconds_ = 0.0F;
}

// Ends whatever was under way: a round queued by the old match is dropped,
// and its rocks, balls, gulls and cosmetic bits free their slots now, before
// the next round needs them.
void Match::clearRound()
{
    ++generation_;
    for (const auto& object : world_.objects()) {
        if (object->tag() != "ship" && object->tag() != "sea") {
            world_.destroy(object->id());
        }
    }
    world_.flushDestroyed();
    rocks_.fill(nullptr);
    blasts_.clear();
    sinking_ = false;
    for (const Side side : {Side::Left, Side::Right}) {
        ships_[index(side)]->get<Collider>()->layers = shipLayer;
        ships_[index(side)]->get<Transform>()->x = startShipX(side);
        shipMotion_[index(side)]->velocityX = 0.0F;
    }
}

void Match::buildRocks()
{
    for (int column = 0; column < terrainColumns; ++column) {
        for (int row = 0; row < terrainRows; ++row) {
            if (!terrain_.solid(column, row)) {
                continue;
            }
            const Rect cell = terrain_.cellBounds(column, row);
            GameObject& rock = world_.create("rock");
            rock.add<Transform>(cell.x, cell.y, cell.width, cell.height);
            rock.add<Rock>(column, row);
            rock.add<Collider>(Collider::Kind::Trigger, rockLayer);
            rock.setActive(true);
            rocks_[static_cast<std::size_t>(row * terrainColumns + column)] = &rock;
        }
    }
}

void Match::update(const FrameTime& time)
{
    const float dt = static_cast<float>(time.dtSeconds);
    if (dt > 0.0F) {
        outcomeSeconds_ = std::max(0.0F, outcomeSeconds_ - dt);
        for (Blast& blast : blasts_) {
            blast.age += dt;
        }
        blasts_.erase(std::remove_if(blasts_.begin(), blasts_.end(),
                                     [](const Blast& blast) { return blast.age >= blastSeconds; }),
                      blasts_.end());
        if (state_ == State::CpuAiming) {
            cpuTurn(dt);
        }
        if (sinking_) {
            sinkProgress_ = std::min(1.0F, sinkProgress_ + dt / sinkSeconds);
        }
    }
    splitChainShots();

    // Steering: Motion moves the ship under fire, then it is kept inside its
    // lane and to what is left of the sail meter.
    const Side target = other(turn_);
    shipMotion_[index(turn_)]->velocityX = 0.0F;
    shipMotion_[index(target)]->velocityX = canSteer() ? steerAxis_ * steerSpeed : 0.0F;
    Transform& ship = *ships_[index(target)]->get<Transform>();
    const float before = ship.x;
    world_.update(time);
    ship.x = std::clamp(ship.x, laneMin(target), laneMax(target));
    const float moved = std::min(std::abs(ship.x - before), sail_);
    ship.x = before + (ship.x < before ? -moved : moved);
    sail_ -= moved;

    cullStray();
    if (state_ == State::Flying && ballsInFlight() == 0) {
        endTurn();
    }
}

void Match::adjustAim(float angleAxis, float powerAxis, float dt)
{
    if (state_ != State::Aiming) {
        return;
    }
    Shot& shot = shots_[index(turn_)];
    shot = clampShot({shot.angle + angleAxis * angleRate * dt, shot.power + powerAxis * powerRate * dt});
}

void Match::steer(float axis)
{
    steerAxis_ = std::clamp(axis, -1.0F, 1.0F);
}

bool Match::fire(bool chain)
{
    if (state_ != State::Aiming || !human(turn_) || (chain && chainShotsLeft_[index(turn_)] <= 0)) {
        return false;
    }
    if (chain) {
        --chainShotsLeft_[index(turn_)];
    }
    launch(turn_, shots_[index(turn_)], chain);
    return true;
}

float Match::shipX(Side side) const
{
    return ships_[index(side)]->get<Transform>()->x;
}

bool Match::canSteer() const
{
    return state_ == State::Flying && human(other(turn_)) && sail_ > 0.0F;
}

int Match::ballsInFlight() const
{
    int count = 0;
    for (const auto& object : world_.objects()) {
        if (object->isActive() && object->tag() == "ball") {
            ++count;
        }
    }
    return count;
}

void Match::onCollision(const Event& event)
{
    if (event.origin != 0 || event.getOr<std::string>("phase", "") != "enter") {
        return;
    }
    GameObject* a = world_.find(static_cast<ObjectId>(event.getOr<std::int64_t>("a", 0)));
    GameObject* b = world_.find(static_cast<ObjectId>(event.getOr<std::int64_t>("b", 0)));
    if (a == nullptr || b == nullptr || !a->isActive() || !b->isActive()) {
        return;
    }
    if (b->tag() == "ball") {
        std::swap(a, b);
    }
    // Chain-shot balls can overlap each other; only what they hit matters.
    if (a->tag() != "ball" || b->tag() == "ball") {
        return;
    }
    GameObject& ball = *a;
    GameObject& target = *b;
    const Transform& at = *ball.get<Transform>();
    const float x = at.x + ballSize * 0.5F;
    const float y = at.y + ballSize * 0.5F;
    const Side shooter = ball.get<Cannonball>()->shooter;
    remove(ball);

    const std::string& tag = target.tag();
    if (tag == "rock" || tag == "ship") {
        blast(x, y, shooter);
    } else if (tag == "sea") {
        burst(x, seaY, spray, 12, 140.0F, 0.9F);
        show(Outcome::Splash);
    } else if (tag == "gull") {
        // Scared off until the next round.
        remove(target);
        burst(x, y, featherColor, 8, 90.0F, 1.2F);
        show(Outcome::Gull);
    }
}

// A cannonball goes off: it knocks out every rock within blastRadius, and
// sinks a ship close enough to it.
void Match::blast(float x, float y, Side shooter)
{
    blasts_.push_back({x, y, 0.0F});
    show(Outcome::Blast);
    for (const auto& [column, row] : terrain_.carve(x, y, blastRadius)) {
        GameObject*& rock = rocks_[static_cast<std::size_t>(row * terrainColumns + column)];
        if (rock != nullptr) {
            remove(*rock);
            rock = nullptr;
        }
    }
    burst(x, y, rockColor, 14, 150.0F, 0.9F);

    for (const Side side : {Side::Left, Side::Right}) {
        GameObject& ship = *ships_[index(side)];
        if (ship.get<Collider>()->layers == 0U || distanceTo(ship.get<Transform>()->bounds(), x, y) > sinkingReach) {
            continue;
        }
        if (side != shooter) {
            shotHit_ = true;
        }
        show(Outcome::Hit);
        Event death(Events::Death);
        death.set("object", ship.id()).set("cause", "sunk");
        death.priority = EventPriority::High;
        events_.raise(std::move(death));
        return;
    }
}

void Match::onDeath(const Event& event)
{
    if (event.origin != 0 || event.getOr<std::string>("cause", "") != "sunk") {
        return;
    }
    GameObject* object = world_.find(static_cast<ObjectId>(event.getOr<std::int64_t>("object", 0)));
    const Ship* ship = object != nullptr ? object->get<Ship>() : nullptr;
    if (ship == nullptr || state_ == State::RoundOver || state_ == State::MatchOver || state_ == State::Title) {
        return;
    }
    // A point to the other side, whoever fired: sinking yourself counts too.
    const Side loser = ship->side;
    const Side winner = other(loser);
    object->get<Collider>()->layers = 0U;
    sinking_ = true;
    sunk_ = loser;
    sinkProgress_ = 0.0F;
    ++points_[index(winner)];
    for (const auto& leftover : world_.objects()) {
        if (leftover->isActive() && leftover->tag() == "ball") {
            remove(*leftover);
        }
    }
    // More splinters than the cosmetic budget on purpose, so the pool counter
    // shows the skipping.
    const Rect hull = object->get<Transform>()->bounds();
    burst(hull.x + shipWidth * 0.5F, hull.y + shipHeight * 0.5F, woodColor, sinkingBits, 220.0F, 1.6F);

    if (points_[index(winner)] >= pointsToWin) {
        state_ = State::MatchOver;
        return;
    }
    state_ = State::RoundOver;
    Event round(Events::Spawn);
    round.set("kind", "round").set("round", round_ + 1).set("generation", static_cast<std::int64_t>(generation_));
    round.priority = EventPriority::High;
    events_.raise(std::move(round), ticsFor(roundBreakSeconds));
}

void Match::onSpawn(const Event& event)
{
    if (event.origin != 0 || event.getOr<std::string>("kind", "") != "round" ||
        event.getOr<std::int64_t>("generation", -1) != static_cast<std::int64_t>(generation_)) {
        return;
    }
    round_ = static_cast<int>(event.getOr<std::int64_t>("round", 1));
    sinkProgress_ = 0.0F;
    // New rocks for every round, built once the old ones have freed their
    // slots. The generation is kept, so this round's events stay valid.
    const std::uint64_t generation = generation_;
    clearRound();
    generation_ = generation;
    terrain_ = Terrain::generate(static_cast<std::uint32_t>(rng_()));
    buildRocks();
    releaseGulls();

    // Rounds alternate who fires first.
    cpuMisses_ = 0;
    shotHit_ = false;
    beginTurn(round_ % 2 == 1 ? Side::Left : Side::Right);
}

void Match::launch(Side shooter, Shot shot, bool chain)
{
    makeBall(shooter, muzzleX(shooter, shipX(shooter)), muzzleY(), launchVelocity(shot, shooter), chain,
             chain ? chainBallColor : ballColor);
    state_ = State::Flying;
    shotHit_ = false;
}

void Match::makeBall(Side shooter, float x, float y, Velocity velocity, bool chain, Color color)
{
    GameObject& ball = world_.create("ball");
    ball.add<Transform>(x, y, ballSize, ballSize);
    Motion& motion = ball.add<Motion>(velocity.x, velocity.y);
    ball.add<Gravity>(gravity);
    // Wind first each frame, then Gravity, then Motion: the order simulate()
    // assumes, so the computer's aim matches the real flight.
    ball.add<Behavior>([this, &motion](GameObject&, const FrameTime& time) {
        motion.velocityX += wind_ * static_cast<float>(time.dtSeconds);
    });
    ball.add<Collider>(Collider::Kind::Trigger, ballLayers);
    ball.add<Renderable>(color).layer = 5;
    ball.add<Cannonball>(shooter, chain);
    ball.setActive(true);
}

// A chain-shot ball splits into three once it starts to come down. The
// pieces keep the chain colour but do not split again.
void Match::splitChainShots()
{
    std::vector<GameObject*> splitting;
    for (const auto& object : world_.objects()) {
        const Cannonball* ball = object->get<Cannonball>();
        if (object->isActive() && ball != nullptr && ball->chain && object->get<Motion>()->velocityY >= 0.0F) {
            splitting.push_back(object.get());
        }
    }
    for (GameObject* original : splitting) {
        const Transform& at = *original->get<Transform>();
        const Motion& motion = *original->get<Motion>();
        const Side shooter = original->get<Cannonball>()->shooter;
        remove(*original);
        for (const float factor : {1.0F - chainSpread, 1.0F, 1.0F + chainSpread}) {
            makeBall(shooter, at.x, at.y, {motion.velocityX * factor, motion.velocityY}, false, chainBallColor);
        }
    }
}

void Match::cullStray()
{
    for (const auto& object : world_.objects()) {
        if (!object->isActive() || object->tag() != "ball") {
            continue;
        }
        const Transform& at = *object->get<Transform>();
        if (at.x < -60.0F || at.x > width + 60.0F || at.y > height + 20.0F) {
            remove(*object);
            show(Outcome::Miss);
        }
    }
}

void Match::endTurn()
{
    if (!human(turn_) && !shotHit_) {
        ++cpuMisses_;
    }
    beginTurn(other(turn_));
}

void Match::beginTurn(Side side)
{
    turn_ = side;
    wind_ = rollWind(roll(), difficulty().maxWind);
    // The ship this turn fires at gets fresh sail to dodge with.
    sail_ = difficulty().sailPerTurn;
    if (human(side)) {
        state_ = State::Aiming;
        return;
    }
    state_ = State::CpuAiming;
    cpuTimer_ = cpuThinkSeconds;
    // The aim is worked out now, while no ball is flying, rather than on the
    // frame it fires: the search is the slowest thing the game does, and a
    // long launch frame would give the new ball a longer first step than
    // simulate() assumed. It aims at a point beside where your ship is now,
    // closer with every miss, so steering once the ball is away can dodge it.
    const float error = aimError(cpuMisses_, difficulty());
    const float offset = error * (0.5F + 0.5F * roll()) * (roll() < 0.5F ? -1.0F : 1.0F);
    cpuFrom_ = shots_[index(side)];
    cpuPlan_ = aimAt(side, shipX(side), shipX(other(side)) + shipWidth * 0.5F + offset, wind_, terrain_);
}

void Match::cpuTurn(float dt)
{
    cpuTimer_ = std::max(0.0F, cpuTimer_ - dt);
    // The cannon swings from its last aim to the planned one while thinking.
    const float progress = 1.0F - cpuTimer_ / cpuThinkSeconds;
    shots_[index(turn_)] = {cpuFrom_.angle + (cpuPlan_.angle - cpuFrom_.angle) * progress,
                            cpuFrom_.power + (cpuPlan_.power - cpuFrom_.power) * progress};
    if (cpuTimer_ > 0.0F) {
        return;
    }
    shots_[index(turn_)] = cpuPlan_;
    launch(turn_, cpuPlan_, false);
}

void Match::releaseGulls()
{
    for (const auto& object : world_.objects()) {
        if (object->isActive() && object->tag() == "gull") {
            remove(*object);
        }
    }
    for (const GullPath& path : gullPaths) {
        GameObject& gull = world_.create("gull");
        // Placed where its path begins, so PathMover's first step is small.
        const float x = path.circular ? path.circle.centerX + path.circle.radius : path.linear.startX;
        const float y = path.circular ? path.circle.centerY : path.linear.startY;
        gull.add<Transform>(x, y, 22.0F, 12.0F);
        if (path.circular) {
            gull.add<PathMover>(path.circle, path.speed);
        } else {
            gull.add<PathMover>(path.linear, path.speed);
        }
        gull.add<Collider>(Collider::Kind::Trigger, gullLayer);
        gull.setActive(true);
    }
}

void Match::show(Outcome outcome)
{
    outcome_ = outcome;
    outcomeSeconds_ = outcomeSeconds;
}

void Match::burst(float x, float y, Color color, int count, float speed, float seconds)
{
    for (int i = 0; i < count; ++i) {
        const float angle = twoPi * roll();
        const float launch = speed * (0.4F + 0.6F * roll());
        if (!spawnBit(x, y, std::cos(angle) * launch, std::sin(angle) * launch - speed * 0.6F, color,
                      seconds * (0.6F + 0.4F * roll()))) {
            skipped_ += static_cast<std::uint64_t>(count - i - 1);
            return;
        }
    }
}

bool Match::spawnBit(float x, float y, float velocityX, float velocityY, Color color, float seconds)
{
    // Rocks fill much of the pool, so cosmetics are counted on their own
    // against the slots beyond the reserve.
    GameObject* bit = Arcade::cosmeticSlotFree(world_, "bit", gameplayReserve) ? world_.tryCreate("bit") : nullptr;
    if (bit == nullptr) {
        ++skipped_;
        return false;
    }
    bit->add<Transform>(x - 2.0F, y - 2.0F, 4.0F, 4.0F);
    bit->add<Motion>(velocityX, velocityY);
    bit->add<Gravity>(gravity);
    bit->add<Renderable>(color).layer = 6;
    bit->add<Arcade::Lifetime>(world_, seconds);
    bit->setActive(true);
    return true;
}

void Match::remove(GameObject& object)
{
    object.setActive(false);
    world_.destroy(object.id());
}

} // namespace PirateCannons
