#include "PirateCannonsMatch.hpp"
#include "PirateCannonsRules.hpp"

#include "Components.hpp"
#include "EventManager.hpp"
#include "TimeSource.hpp"
#include "TimeUnits.hpp"
#include "Timeline.hpp"
#include "World.hpp"

#include <cmath>
#include <iostream>

#define EXPECT(condition) do { \
    if (!(condition)) { \
        std::cerr << "FAILED: " #condition " at line " << __LINE__ << '\n'; \
        return 1; \
    } \
} while (false)

namespace {

using namespace PirateCannons;

constexpr std::int64_t frameNs = kNsPerSec / loopHz;

// A match on a hand-stepped game timeline, run the way Engine::run runs it:
// update, then dispatch.
struct Harness {
    ManualClock real;
    Timeline gameTime{real, kNsPerUs};
    EventManager events{gameTime};
    Match match{events, 11};

    explicit Harness(Mode mode = Mode::VsComputer, Level level = Level::Easy)
    {
        match.start(mode, level);
        events.dispatch();
    }

    void step(double seconds)
    {
        const auto frames = static_cast<int>(std::lround(seconds * static_cast<double>(loopHz)));
        for (int i = 0; i < frames; ++i) {
            const std::int64_t before = gameTime.now();
            real.advance(frameNs);
            const std::int64_t after = gameTime.now();
            match.update(FrameTime{static_cast<double>(after - before) / kGameTicsPerSecond, after});
            events.dispatch();
        }
    }

    // Steps until `done` holds, for at most `seconds`.
    template <class Done>
    bool stepUntil(Done done, double seconds = 10.0)
    {
        for (int i = 0; i < static_cast<int>(seconds * static_cast<double>(loopHz)); ++i) {
            if (done()) {
                return true;
            }
            step(1.0 / static_cast<double>(loopHz));
        }
        return done();
    }

    // Scares the gulls off, so a test's shot is not decided by them.
    void calm()
    {
        for (const auto& object : match.world().objects()) {
            if (object->tag() == "gull") {
                object->setActive(false);
                match.world().destroy(object->id());
            }
        }
    }

    // Sets the cannon of the side whose turn it is through the controls.
    void aim(Shot target)
    {
        const Side side = match.turn();
        const float turn = target.angle - match.shot(side).angle;
        match.adjustAim(turn >= 0.0F ? 1.0F : -1.0F, 0.0F, std::abs(turn) / angleRate);
        const float push = target.power - match.shot(side).power;
        match.adjustAim(0.0F, push >= 0.0F ? 1.0F : -1.0F, std::abs(push) / powerRate);
    }

    // A cannonball fired by `shooter`, already touching `box`.
    void ballAt(float x, float y, Side shooter)
    {
        GameObject& ball = match.world().create("ball");
        ball.add<Transform>(x, y, ballSize, ballSize);
        ball.add<Collider>(Collider::Kind::Trigger, ballLayers);
        ball.add<Cannonball>(shooter, false);
        ball.setActive(true);
        step(1.0 / static_cast<double>(loopHz));
    }

    // A cannonball fired by `shooter`, already touching `target`'s ship.
    void ballOn(Side target, Side shooter)
    {
        ballAt(match.shipX(target) + shipWidth * 0.5F, shipY + 4.0F, shooter);
    }

    // Sinks the right ship, then waits for the next round to start.
    void sinkRight()
    {
        ballOn(Side::Right, Side::Left);
        step(roundBreakSeconds + 0.05);
    }

    int count(const char* tag) const
    {
        int total = 0;
        for (const auto& object : match.world().objects()) {
            total += object->isActive() && object->tag() == tag ? 1 : 0;
        }
        return total;
    }
};

int checkRules()
{
    const Velocity right = launchVelocity({45.0F, 100.0F}, Side::Left);
    EXPECT(std::abs(right.x - 70.71F) < 0.01F && std::abs(right.y + 70.71F) < 0.01F);
    const Velocity left = launchVelocity({45.0F, 100.0F}, Side::Right);
    EXPECT(left.x < 0.0F && std::abs(left.x + right.x) < 1e-4F);

    const Shot clamped = clampShot({95.0F, 50.0F});
    EXPECT(clamped.angle == maxAngle && clamped.power == minPower);

    // With no rocks and no wind, the flight matches the range formula
    // v^2 sin(2a) / g to within a frame's travel.
    const Terrain open;
    const float x0 = 10.0F;
    const float y0 = 100.0F;
    const Velocity v = launchVelocity({45.0F, 300.0F}, Side::Left);
    const Flight flight = simulate(x0, y0, v, 0.0F, y0 + ballSize, open);
    const float range = 300.0F * 300.0F / gravity;
    EXPECT(!flight.hitRock);
    EXPECT(std::abs((flight.x - x0) - range) < range * 0.02F);
    // A following wind carries the ball further.
    EXPECT(simulate(x0, y0, v, 40.0F, y0 + ballSize, open).x > flight.x);

    // Harder levels aim closer, settle closer, blow harder and leave less
    // room to dodge.
    const Difficulty& easy = difficultyFor(Level::Easy);
    const Difficulty& normal = difficultyFor(Level::Normal);
    const Difficulty& hard = difficultyFor(Level::Hard);
    EXPECT(easy.startError > normal.startError && normal.startError > hard.startError);
    EXPECT(easy.minError > normal.minError && normal.minError > hard.minError);
    EXPECT(easy.maxWind < normal.maxWind && normal.maxWind < hard.maxWind);
    EXPECT(easy.sailPerTurn > normal.sailPerTurn && normal.sailPerTurn > hard.sailPerTurn);
    EXPECT(aimError(0, normal) == normal.startError);
    EXPECT(aimError(1, normal) < aimError(0, normal));
    EXPECT(aimError(100, normal) == normal.minError);
    EXPECT(rollWind(0.0F, 50.0F) == -50.0F && rollWind(1.0F, 50.0F) == 50.0F);

    // The chain-shot chord counts only when all three keys went down together.
    EXPECT(Arcade::pressedTogether({5.0, 5.05, 5.18}));
    EXPECT(!Arcade::pressedTogether({1.0, 5.0, 5.05}));
    return 0;
}

int checkTerrain()
{
    // The same seed builds the same rocks; the middle stands taller than the
    // edges.
    const Terrain terrain = Terrain::generate(42);
    const Terrain again = Terrain::generate(42);
    int height[terrainColumns] = {};
    for (int column = 0; column < terrainColumns; ++column) {
        for (int row = 0; row < terrainRows; ++row) {
            EXPECT(terrain.solid(column, row) == again.solid(column, row));
            height[column] += terrain.solid(column, row) ? 1 : 0;
        }
    }
    EXPECT(terrain.count() > 0);
    EXPECT(height[terrainColumns / 2] > height[0] && height[terrainColumns / 2] > height[terrainColumns - 1]);

    // A blast clears the cells around it and no others.
    Terrain blasted = terrain;
    const Rect middle = blasted.cellBounds(terrainColumns / 2, 0);
    EXPECT(blasted.solid(terrainColumns / 2, 0));
    const auto cleared = blasted.carve(middle.x + cellSize * 0.5F, middle.y + cellSize * 0.5F, blastRadius);
    EXPECT(!cleared.empty() && !blasted.solid(terrainColumns / 2, 0));
    EXPECT(blasted.count() == terrain.count() - static_cast<int>(cleared.size()));
    EXPECT(blasted.solid(terrainColumns / 2, 4) == terrain.solid(terrainColumns / 2, 4));
    EXPECT(blasted.overlaps(blasted.cellBounds(0, 0)) == blasted.solid(0, 0));

    // The computer's best shot clears the rocks when it can and comes down on
    // target.
    const float target = leftShipX + shipWidth * 0.5F;
    for (const float wind : {-60.0F, 0.0F, 35.0F}) {
        const Shot shot = aimAt(Side::Right, rightShipX, target, wind, terrain);
        const Flight aimed = simulate(muzzleX(Side::Right, rightShipX), muzzleY(), launchVelocity(shot, Side::Right),
                                      wind, shipY + 8.0F, terrain);
        EXPECT(!aimed.hitRock);
        EXPECT(std::abs(aimed.x + ballSize * 0.5F - target) < shipWidth * 0.5F);
    }
    return 0;
}

int checkTitleAndModes()
{
    ManualClock real;
    Timeline gameTime(real, kNsPerUs);
    EventManager events(gameTime);
    Match match(events, 3);
    events.dispatch();
    // Nothing happens until a mode is chosen; the title shows rocks.
    EXPECT(match.state() == Match::State::Title);
    EXPECT(match.terrain().count() > 0);
    EXPECT(!match.fire(false));

    match.start(Mode::VsComputer, Level::Hard);
    events.dispatch();
    EXPECT(match.state() == Match::State::Aiming && match.level() == Level::Hard);
    EXPECT(match.human(Side::Left) && !match.human(Side::Right));

    match.start(Mode::TwoPlayers, Level::Easy);
    events.dispatch();
    EXPECT(match.human(Side::Left) && match.human(Side::Right));
    // Two players play at Normal's wind and dodging.
    EXPECT(match.difficulty().maxWind == difficultyFor(Level::Normal).maxWind);
    match.toTitle();
    EXPECT(match.state() == Match::State::Title);
    return 0;
}

int checkStart()
{
    Harness h;
    EXPECT(h.match.world().objectCapacity() == objectCapacity);
    EXPECT(h.match.round() == 1);
    EXPECT(h.match.turn() == Side::Left);
    EXPECT(h.match.state() == Match::State::Aiming);
    EXPECT(h.match.points(Side::Left) == 0 && h.match.points(Side::Right) == 0);
    EXPECT(h.count("gull") == gulls);
    // One rock object per solid cell.
    EXPECT(h.count("rock") == h.match.terrain().count());
    return 0;
}

int checkAimedShotSinks()
{
    // The rules' flight model and the real one (Behavior wind, Gravity,
    // Motion) agree well enough that an aimed shot lands, and one hit sinks
    // a ship for a point.
    Harness h;
    h.calm();
    const float target = h.match.shipX(Side::Right) + shipWidth * 0.5F;
    h.aim(aimAt(Side::Left, h.match.shipX(Side::Left), target, h.match.wind(), h.match.terrain()));
    EXPECT(h.match.fire(false));
    EXPECT(h.match.state() == Match::State::Flying);
    EXPECT(!h.match.fire(false));
    EXPECT(h.stepUntil([&] { return h.match.state() != Match::State::Flying; }));
    EXPECT(h.match.points(Side::Left) == 1);
    EXPECT(h.match.state() == Match::State::RoundOver && h.match.sinking(Side::Right));
    return 0;
}

int checkBlastCarvesRocks()
{
    Harness h;
    const Terrain before = h.match.terrain();
    // The tallest column's top rock.
    int column = terrainColumns / 2;
    int row = terrainRows - 1;
    while (row > 0 && !before.solid(column, row)) {
        --row;
    }
    EXPECT(before.solid(column, row));
    const Rect cell = before.cellBounds(column, row);
    const int rocksBefore = h.count("rock");
    h.ballAt(cell.x + 5.0F, cell.y + 5.0F, Side::Left);
    EXPECT(!h.match.terrain().solid(column, row));
    EXPECT(h.match.terrain().count() < before.count());
    EXPECT(h.count("rock") == h.match.terrain().count() && h.count("rock") < rocksBefore);
    EXPECT(h.match.outcome() == Match::Outcome::Blast);
    EXPECT(!h.match.blasts().empty());
    // Far from both ships: nobody sinks.
    EXPECT(h.match.points(Side::Left) == 0 && h.match.points(Side::Right) == 0);
    return 0;
}

int checkRoundsAndPool()
{
    Harness h;
    const Terrain first = h.match.terrain();
    h.ballOn(Side::Right, Side::Left);
    EXPECT(h.match.state() == Match::State::RoundOver);
    EXPECT(h.match.points(Side::Left) == 1);
    // The sinking ship throws more splinters than the cosmetic budget: the
    // budget fills, the rest are skipped, and the pool never overflows.
    EXPECT(h.match.cosmeticsSkipped() > 0);
    EXPECT(h.count("bit") > 0 && h.count("bit") <= static_cast<int>(objectCapacity - gameplayReserve));
    EXPECT(h.match.world().objects().size() <= objectCapacity);

    // The next round waits on game time: pausing holds it.
    h.gameTime.togglePause();
    h.step(roundBreakSeconds + 1.0);
    EXPECT(h.match.round() == 1);
    h.gameTime.togglePause();
    h.step(roundBreakSeconds + 0.05);
    EXPECT(h.match.round() == 2);
    // New rocks, ships back in place, and the computer fires first.
    bool different = false;
    for (int column = 0; column < terrainColumns && !different; ++column) {
        for (int row = 0; row < terrainRows; ++row) {
            different = different || first.solid(column, row) != h.match.terrain().solid(column, row);
        }
    }
    EXPECT(different);
    EXPECT(h.count("rock") == h.match.terrain().count());
    EXPECT(h.match.turn() == Side::Right && h.match.state() == Match::State::CpuAiming);
    EXPECT(h.count("gull") == gulls);

    // First to pointsToWin.
    h.sinkRight();
    h.ballOn(Side::Right, Side::Left);
    EXPECT(h.match.state() == Match::State::MatchOver);
    EXPECT(h.match.points(Side::Left) == pointsToWin);

    h.match.restart();
    h.events.dispatch();
    EXPECT(h.match.round() == 1 && h.match.points(Side::Left) == 0);
    EXPECT(h.match.state() == Match::State::Aiming);
    EXPECT(h.match.chainShotsLeft(Side::Left) == chainShotsPerMatch);
    return 0;
}

int checkCpuTurnAndDodging()
{
    Harness h;
    h.calm();
    h.aim({70.0F, 300.0F});
    EXPECT(h.match.fire(false));
    EXPECT(h.stepUntil([&] { return h.match.state() == Match::State::CpuAiming; }));
    // The computer plans as its turn starts, swings its cannon there while
    // thinking, then fires exactly that shot.
    const Shot before = h.match.shot(Side::Right);
    h.step(cpuThinkSeconds * 0.5);
    const Shot midway = h.match.shot(Side::Right);
    EXPECT(midway.angle != before.angle || midway.power != before.power);
    EXPECT(h.stepUntil([&] { return h.match.state() == Match::State::Flying; }));

    // While its ball is in the air, your ship can steer, as far as the sail
    // allows and within its lane.
    EXPECT(h.match.canSteer());
    EXPECT(h.match.sailLeft() == difficultyFor(Level::Easy).sailPerTurn);
    h.match.steer(1.0F);
    h.step(0.2);
    const float moved = h.match.shipX(Side::Left) - leftShipX;
    EXPECT(moved > 0.0F);
    EXPECT(std::abs(h.match.sailLeft() - (difficultyFor(Level::Easy).sailPerTurn - moved)) < 0.01F);
    h.step(3.0);
    EXPECT(h.match.shipX(Side::Left) <= leftLaneMax);
    h.match.steer(0.0F);
    EXPECT(h.stepUntil([&] { return h.match.state() == Match::State::Aiming || h.match.state() == Match::State::RoundOver; }));
    return 0;
}

int checkTwoPlayers()
{
    Harness h(Mode::TwoPlayers);
    h.calm();
    // Player 1 fires; player 2 dodges with the sail, then has a turn to aim.
    h.aim({70.0F, 300.0F});
    EXPECT(h.match.fire(false));
    EXPECT(h.match.canSteer());
    h.match.steer(-1.0F);
    h.step(0.2);
    EXPECT(h.match.shipX(Side::Right) < rightShipX);
    h.match.steer(0.0F);
    EXPECT(h.stepUntil([&] { return h.match.state() != Match::State::Flying; }));
    EXPECT(h.match.turn() == Side::Right && h.match.state() == Match::State::Aiming);
    const Shot before = h.match.shot(Side::Right);
    h.aim({60.0F, 500.0F});
    EXPECT(h.match.shot(Side::Right).angle != before.angle);
    EXPECT(h.match.shot(Side::Left).angle == 70.0F);
    EXPECT(h.match.fire(false));
    EXPECT(h.match.state() == Match::State::Flying);
    return 0;
}

int checkChainShot()
{
    Harness h;
    h.calm();
    h.aim({70.0F, 450.0F});
    EXPECT(h.match.fire(true));
    EXPECT(h.match.chainShotsLeft(Side::Left) == chainShotsPerMatch - 1);
    EXPECT(h.match.ballsInFlight() == 1);
    const Color chainColor = h.match.world().findByTag("ball")->get<Renderable>()->color;
    // Splits in three once it starts to come down, keeping the chain colour.
    EXPECT(h.stepUntil([&] { return h.match.ballsInFlight() == 3; }, 3.0));
    for (const auto& object : h.match.world().objects()) {
        if (object->isActive() && object->tag() == "ball") {
            const Color color = object->get<Renderable>()->color;
            EXPECT(color.red == chainColor.red && color.green == chainColor.green && color.blue == chainColor.blue);
        }
    }
    return 0;
}

int checkRestartDropsStaleRound()
{
    Harness h;
    h.ballOn(Side::Right, Side::Left);
    EXPECT(h.match.state() == Match::State::RoundOver);
    h.match.restart();
    h.events.dispatch();
    // The old match's round 2, due now, is dropped.
    h.step(roundBreakSeconds + 0.1);
    EXPECT(h.match.round() == 1);
    EXPECT(h.match.points(Side::Left) == 0);
    return 0;
}

} // namespace

int main()
{
    const int failures = checkRules() + checkTerrain() + checkTitleAndModes() + checkStart() + checkAimedShotSinks() +
                         checkBlastCarvesRocks() + checkRoundsAndPool() + checkCpuTurnAndDodging() +
                         checkTwoPlayers() + checkChainShot() + checkRestartDropsStaleRound();
    if (failures != 0) {
        std::cerr << failures << " Pirate Cannons check(s) failed\n";
        return 1;
    }
    std::cout << "All Pirate Cannons checks passed\n";
    return 0;
}
