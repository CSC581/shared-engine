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
// update, then dispatch. Easy has no kraken, so a test's shot is not decided
// by where a tentacle happens to be.
struct Harness {
    ManualClock real;
    Timeline gameTime{real, kNsPerUs};
    EventManager events{gameTime};
    Match match{events, 11};

    explicit Harness(Level level = Level::Easy)
    {
        match.start(level);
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

    // Sets the player's cannon to `target` through the aiming controls.
    void aim(Shot target)
    {
        const float turn = target.angle - match.shot(Side::Player).angle;
        match.adjustAim(turn >= 0.0F ? 1.0F : -1.0F, 0.0F, std::abs(turn) / angleRate);
        const float push = target.power - match.shot(Side::Player).power;
        match.adjustAim(0.0F, push >= 0.0F ? 1.0F : -1.0F, std::abs(push) / powerRate);
    }

    // A cannonball fired by `shooter`, already touching `target`'s ship.
    void ballOn(Side target, Side shooter, Ammo ammo = Ammo::Round)
    {
        GameObject& ball = match.world().create("ball");
        ball.add<Transform>(match.shipX(target) + shipWidth * 0.5F, shipY + 4.0F, ballSize, ballSize);
        ball.add<Collider>(Collider::Kind::Trigger, ballLayers);
        ball.add<Cannonball>(shooter, false, ammo);
        ball.setActive(true);
        step(1.0 / static_cast<double>(loopHz));
    }

    // Plays turns until it is the player's turn to aim again.
    bool untilPlayerAims() { return stepUntil([this] { return match.state() == Match::State::Aiming; }, 20.0); }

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
    const Velocity right = launchVelocity({45.0F, 100.0F}, Side::Player);
    EXPECT(std::abs(right.x - 70.71F) < 0.01F && std::abs(right.y + 70.71F) < 0.01F);
    const Velocity left = launchVelocity({45.0F, 100.0F}, Side::Cpu);
    EXPECT(left.x < 0.0F && std::abs(left.x + right.x) < 1e-4F);

    const Shot clamped = clampShot({95.0F, 50.0F});
    EXPECT(clamped.angle == maxAngle && clamped.power == minPower);

    // With no wind and no island in the way, the flight matches the range
    // formula v^2 sin(2a) / g to within a frame's travel.
    const float x0 = 10.0F;
    const float y0 = 100.0F;
    const Velocity v = launchVelocity({45.0F, 300.0F}, Side::Player);
    const Flight flight = simulate(x0, y0, v, 0.0F, y0 + ballSize);
    const float range = 300.0F * 300.0F / gravity;
    EXPECT(!flight.hitIsland);
    EXPECT(std::abs((flight.x - x0) - range) < range * 0.02F);
    // A following wind carries the ball further.
    EXPECT(simulate(x0, y0, v, 40.0F, y0 + ballSize).x > flight.x);
    // A flat shot from the player's ship meets the island on its way down.
    EXPECT(simulate(muzzleX(Side::Player, playerShipX), muzzleY(), launchVelocity({15.0F, 450.0F}, Side::Player),
                    0.0F, seaY).hitIsland);

    // The computer's best shot clears the island and comes down on target.
    const Rect hull = shipBounds(Side::Player);
    const float target = hull.x + hull.width * 0.5F;
    for (const float wind : {-60.0F, 0.0F, 35.0F}) {
        const Shot shot = aimAt(Side::Cpu, cpuShipX, target, wind);
        const Flight aimed =
            simulate(muzzleX(Side::Cpu, cpuShipX), muzzleY(), launchVelocity(shot, Side::Cpu), wind, shipY + 8.0F);
        EXPECT(!aimed.hitIsland);
        EXPECT(std::abs(aimed.x + ballSize * 0.5F - target) < hull.width * 0.5F);
    }

    // Harder levels aim closer, settle closer, blow harder and leave less
    // room to dodge; only Easy has no kraken.
    const Difficulty& easy = difficultyFor(Level::Easy);
    const Difficulty& normal = difficultyFor(Level::Normal);
    const Difficulty& hard = difficultyFor(Level::Hard);
    EXPECT(easy.startError > normal.startError && normal.startError > hard.startError);
    EXPECT(easy.minError > normal.minError && normal.minError > hard.minError);
    EXPECT(easy.maxWind < normal.maxWind && normal.maxWind < hard.maxWind);
    EXPECT(easy.sailPerTurn > normal.sailPerTurn && normal.sailPerTurn > hard.sailPerTurn);
    EXPECT(!easy.kraken && normal.kraken && hard.kraken);
    EXPECT(aimError(0, normal) == normal.startError);
    EXPECT(aimError(1, normal) < aimError(0, normal));
    EXPECT(aimError(100, normal) == normal.minError);
    EXPECT(rollWind(0.0F, 50.0F) == -50.0F && rollWind(1.0F, 50.0F) == 50.0F);
    EXPECT(ammoStats(Ammo::Heavy).damage == 2 && ammoStats(Ammo::Heavy).gravity > gravity);
    EXPECT(ammoStats(Ammo::Round).damage == 1 && ammoStats(Ammo::Skipper).damage == 1);
    // The chain-shot chord counts only when all three keys went down together.
    EXPECT(Arcade::pressedTogether({5.0, 5.05, 5.18}));
    EXPECT(!Arcade::pressedTogether({1.0, 5.0, 5.05}));
    return 0;
}

int checkTitle()
{
    ManualClock real;
    Timeline gameTime(real, kNsPerUs);
    EventManager events(gameTime);
    Match match(events, 3);
    events.dispatch();
    // Nothing happens until a level is chosen.
    EXPECT(match.state() == Match::State::Title);
    EXPECT(!match.fire(false));
    match.start(Level::Hard);
    events.dispatch();
    EXPECT(match.state() == Match::State::Aiming && match.level() == Level::Hard);
    match.toTitle();
    EXPECT(match.state() == Match::State::Title);
    return 0;
}

int checkStart()
{
    Harness h;
    EXPECT(h.match.world().objectCapacity() == objectCapacity);
    EXPECT(h.match.round() == 1);
    EXPECT(h.match.turn() == Side::Player);
    EXPECT(h.match.state() == Match::State::Aiming);
    EXPECT(h.match.hp(Side::Player) == shipHp && h.match.hp(Side::Cpu) == shipHp);
    EXPECT(h.count("gull") == gulls);
    return 0;
}

int checkAimedShotHitsInTheWorld()
{
    // The rules' flight model and the real one (Behavior wind, Gravity,
    // Motion) agree well enough that an aimed shot lands.
    Harness h;
    h.calm();
    const Rect hull = shipBounds(Side::Cpu);
    h.aim(aimAt(Side::Player, h.match.shipX(Side::Player), hull.x + hull.width * 0.5F, h.match.wind()));
    EXPECT(h.match.fire(false));
    EXPECT(h.match.state() == Match::State::Flying);
    EXPECT(!h.match.fire(false));
    EXPECT(h.stepUntil([&] { return h.match.state() != Match::State::Flying; }));
    EXPECT(h.match.hp(Side::Cpu) == shipHp - 1);
    EXPECT(h.match.turn() == Side::Cpu && h.match.state() == Match::State::CpuAiming);
    return 0;
}

int checkCpuTurn()
{
    Harness h;
    h.calm();
    EXPECT(h.match.fire(false));
    EXPECT(h.stepUntil([&] { return h.match.state() == Match::State::CpuAiming; }));
    // The computer plans its shot as its turn starts, swings the cannon
    // towards it while thinking, then fires exactly that shot.
    const Shot before = h.match.shot(Side::Cpu);
    h.step(cpuThinkSeconds * 0.5);
    EXPECT(h.match.state() == Match::State::CpuAiming);
    const Shot midway = h.match.shot(Side::Cpu);
    EXPECT(midway.angle != before.angle || midway.power != before.power);
    EXPECT(h.stepUntil([&] { return h.match.state() == Match::State::Flying; }));
    const Shot fired = h.match.shot(Side::Cpu);
    h.step(0.2);
    EXPECT(h.match.shot(Side::Cpu).angle == fired.angle && h.match.shot(Side::Cpu).power == fired.power);
    EXPECT(h.stepUntil([&] { return h.match.state() == Match::State::Aiming; }));
    EXPECT(h.match.turn() == Side::Player);
    // A miss counts towards the next aim's smaller error; a hit does not.
    EXPECT(h.match.cpuMisses() == (h.match.hp(Side::Player) == shipHp ? 1 : 0));
    return 0;
}

int checkRoundsAndPool()
{
    Harness h;
    for (int i = 0; i < shipHp; ++i) {
        h.ballOn(Side::Cpu, Side::Player);
    }
    EXPECT(h.match.state() == Match::State::RoundOver);
    EXPECT(h.match.roundsWon(Side::Player) == 1);
    EXPECT(h.match.sinking() == Side::Cpu);
    // The sinking ship throws more splinters than the cosmetic budget.
    EXPECT(h.match.cosmeticsSkipped() > 0);
    EXPECT(h.match.world().objects().size() + gameplayReserve <= objectCapacity);

    // The next round waits on game time: pausing holds it.
    h.gameTime.togglePause();
    h.step(roundBreakSeconds + 1.0);
    EXPECT(h.match.round() == 1);
    h.gameTime.togglePause();
    h.step(roundBreakSeconds + 0.05);
    EXPECT(h.match.round() == 2);
    EXPECT(h.match.hp(Side::Cpu) == shipHp);
    EXPECT(h.match.turn() == Side::Cpu && h.match.state() == Match::State::CpuAiming);
    EXPECT(h.count("gull") == gulls);

    for (int i = 0; i < shipHp; ++i) {
        h.ballOn(Side::Cpu, Side::Player);
    }
    EXPECT(h.match.state() == Match::State::MatchOver);
    EXPECT(h.match.roundsWon(Side::Player) == roundsToWin);

    h.match.restart();
    h.events.dispatch();
    EXPECT(h.match.round() == 1 && h.match.roundsWon(Side::Player) == 0);
    EXPECT(h.match.state() == Match::State::Aiming);
    EXPECT(h.match.chainShotsLeft() == chainShotsPerMatch);
    return 0;
}

int checkChainShot()
{
    Harness h;
    h.calm();
    h.aim({60.0F, 450.0F});
    EXPECT(h.match.fire(true));
    EXPECT(h.match.chainShotsLeft() == chainShotsPerMatch - 1);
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
    EXPECT(h.stepUntil([&] { return h.match.state() == Match::State::Aiming; }));

    EXPECT(h.match.fire(true));
    EXPECT(h.match.chainShotsLeft() == 0);
    EXPECT(h.stepUntil([&] { return h.match.state() == Match::State::Aiming; }));
    EXPECT(!h.match.fire(true));
    EXPECT(h.match.fire(false));
    return 0;
}

int checkSteering()
{
    Harness h;
    h.calm();
    // Not on your own turn.
    h.match.steer(1.0F);
    h.step(0.5);
    EXPECT(h.match.shipX(Side::Player) == playerShipX);
    h.match.steer(0.0F);

    EXPECT(h.match.fire(false));
    EXPECT(h.stepUntil([&] { return h.match.turn() == Side::Cpu && h.match.state() == Match::State::Flying; }));
    // While the computer's ball is in the air: as far as the sail allows.
    const float sail = h.match.sailLeft();
    EXPECT(sail == difficultyFor(Level::Easy).sailPerTurn);
    EXPECT(h.match.canSteer());
    h.match.steer(1.0F);
    h.step(0.2);
    const float moved = h.match.shipX(Side::Player) - playerShipX;
    EXPECT(moved > 0.0F && std::abs(h.match.sailLeft() - (sail - moved)) < 0.01F);
    h.step(3.0);
    EXPECT(h.match.shipX(Side::Player) <= playerMaxX);
    EXPECT(h.match.shipX(Side::Player) - playerShipX <= sail + 0.01F);
    h.match.steer(0.0F);
    return 0;
}

int checkHeavyAndSkipper()
{
    Harness h;
    // A heavy ball does 2 damage.
    h.ballOn(Side::Cpu, Side::Player, Ammo::Heavy);
    EXPECT(h.match.hp(Side::Cpu) == shipHp - 2);

    // Two heavy shots a round; after the last, the next shot is a round one.
    h.calm();
    EXPECT(h.match.selectAmmo(Ammo::Heavy));
    EXPECT(h.match.fire(false));
    EXPECT(h.match.heavyShotsLeft() == heavyShotsPerRound - 1);
    EXPECT(h.untilPlayerAims());
    EXPECT(h.match.ammo() == Ammo::Heavy);
    EXPECT(h.match.fire(false));
    EXPECT(h.match.heavyShotsLeft() == 0 && h.match.ammo() == Ammo::Round);
    EXPECT(!h.match.selectAmmo(Ammo::Heavy));

    // A skipper bounces off the water once, and the second touch ends it.
    Harness s;
    GameObject& ball = s.match.world().create("ball");
    ball.add<Transform>(250.0F, seaY - ballSize + 2.0F, ballSize, ballSize);
    Motion& motion = ball.add<Motion>(80.0F, 300.0F);
    ball.add<Gravity>(gravity);
    ball.add<Collider>(Collider::Kind::Trigger, ballLayers);
    ball.add<Cannonball>(Side::Player, false, Ammo::Skipper);
    ball.setActive(true);
    s.step(1.0 / static_cast<double>(loopHz));
    EXPECT(ball.isActive() && motion.velocityY < 0.0F);
    EXPECT(s.match.outcome() == Match::Outcome::Skip);
    EXPECT(s.stepUntil([&] { return !ball.isActive(); }, 3.0));
    EXPECT(s.match.outcome() == Match::Outcome::Splash);
    return 0;
}

int checkKraken()
{
    Harness easy;
    EXPECT(easy.count("kraken") == 0);

    Harness h(Level::Normal);
    EXPECT(h.count("kraken") == 2);
    GameObject* tentacle = h.match.world().findByTag("kraken");
    const float startY = tentacle->get<Transform>()->y;
    h.step(1.0);
    EXPECT(tentacle->get<Transform>()->y != startY);

    // A ball that meets a tentacle is spent.
    const Transform& at = *tentacle->get<Transform>();
    GameObject& ball = h.match.world().create("ball");
    ball.add<Transform>(at.x + 4.0F, at.y + 4.0F, ballSize, ballSize);
    ball.add<Collider>(Collider::Kind::Trigger, ballLayers);
    ball.add<Cannonball>(Side::Player, false, Ammo::Round);
    ball.setActive(true);
    h.step(1.0 / static_cast<double>(loopHz));
    EXPECT(!ball.isActive());
    EXPECT(h.match.outcome() == Match::Outcome::Kraken);
    return 0;
}

int checkRestartDropsStaleRound()
{
    Harness h;
    for (int i = 0; i < shipHp; ++i) {
        h.ballOn(Side::Cpu, Side::Player);
    }
    EXPECT(h.match.state() == Match::State::RoundOver);
    h.match.restart();
    h.events.dispatch();
    // The old match's round 2, due now, is dropped.
    h.step(roundBreakSeconds + 0.1);
    EXPECT(h.match.round() == 1);
    EXPECT(h.match.roundsWon(Side::Player) == 0);
    return 0;
}

} // namespace

int main()
{
    const int failures = checkRules() + checkTitle() + checkStart() + checkSteering() + checkHeavyAndSkipper() +
                         checkKraken() + checkAimedShotHitsInTheWorld() + checkCpuTurn() +
                         checkRoundsAndPool() + checkChainShot() + checkRestartDropsStaleRound();
    if (failures != 0) {
        std::cerr << failures << " Pirate Cannons check(s) failed\n";
        return 1;
    }
    std::cout << "All Pirate Cannons checks passed\n";
    return 0;
}
