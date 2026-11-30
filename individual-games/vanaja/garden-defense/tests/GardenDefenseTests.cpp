#include "GardenDefenseMatch.hpp"
#include "GardenDefenseRules.hpp"

#include "Components.hpp"
#include "EventManager.hpp"
#include "TimeSource.hpp"
#include "TimeUnits.hpp"
#include "Timeline.hpp"
#include "World.hpp"

#include <cmath>
#include <iostream>
#include <vector>

#define EXPECT(condition) do { \
    if (!(condition)) { \
        std::cerr << "FAILED: " #condition " at line " << __LINE__ << '\n'; \
        return 1; \
    } \
} while (false)

namespace {

using namespace GardenDefense;

constexpr std::int64_t frameNs = kNsPerSec / loopHz;

// A match on a hand-stepped game timeline, run the way Engine::run runs it:
// update, then dispatch. Hard by default: the fastest march and the most
// seeds.
struct Harness {
    ManualClock real;
    Timeline gameTime{real, kNsPerUs};
    EventManager events{gameTime};
    Match match{events, 7};

    explicit Harness(Level level = Level::Hard)
    {
        match.start(level);
        events.dispatch();
    }

    int startLives() const { return match.difficulty().lives; }

    // A drop that stays put, to fill the drop limit without time passing.
    void parkedDrop()
    {
        GameObject& drop = match.world().create("drop");
        drop.add<Transform>(10.0F, 300.0F, dropWidth, dropHeight);
        drop.setActive(true);
    }

    // `quiet` removes the seeds the pests drop, so a test is not decided by
    // where they happen to fall. `frame` is each frame's length in ns.
    void step(double seconds, bool quiet = true, std::int64_t frame = frameNs)
    {
        const auto frames = static_cast<int>(std::lround(seconds * kNsPerSec / static_cast<double>(frame)));
        for (int i = 0; i < frames; ++i) {
            if (quiet) {
                for (const auto& object : match.world().objects()) {
                    if (object->tag() == "seed") {
                        object->setActive(false);
                        match.world().destroy(object->id());
                    }
                }
            }
            const std::int64_t before = gameTime.now();
            real.advance(frame);
            const std::int64_t after = gameTime.now();
            match.update(FrameTime{static_cast<double>(after - before) / kGameTicsPerSecond, after});
            events.dispatch();
        }
    }

    // A seed right on top of the can.
    void seedOnCan()
    {
        const Transform& can = *match.can().get<Transform>();
        GameObject& seed = match.world().create("seed");
        seed.add<Transform>(can.x + 10.0F, can.y + 4.0F, seedWidth, seedHeight);
        seed.add<Collider>(Collider::Kind::Trigger, seedLayer);
        seed.setActive(true);
    }

    // A seed in the umbrella's canopy, above the can and not touching it.
    GameObject& seedInCanopy()
    {
        const Transform& can = *match.can().get<Transform>();
        GameObject& seed = match.world().create("seed");
        seed.add<Transform>(can.x + (canWidth - seedWidth) * 0.5F, canY - canopyRise + 2.0F, seedWidth, seedHeight);
        seed.add<Collider>(Collider::Kind::Trigger, seedLayer);
        seed.setActive(true);
        return seed;
    }

    void killCan()
    {
        events.raise(Event(Events::Death).set("object", match.can().id()).set("cause", "seed"));
        events.dispatch();
    }

    void sprayEveryPest()
    {
        for (const auto& object : match.world().objects()) {
            if (object->isActive() && object->tag() == "pest") {
                events.raise(Event(Events::Death).set("object", object->id()).set("cause", "sprayed"));
            }
        }
        events.dispatch();
    }

    int count(const char* tag) const
    {
        int total = 0;
        for (const auto& object : match.world().objects()) {
            total += object->isActive() && object->tag() == tag ? 1 : 0;
        }
        return total;
    }

    std::vector<Transform*> pests()
    {
        std::vector<Transform*> result;
        for (const auto& object : match.world().objects()) {
            if (object->isActive() && object->tag() == "pest") {
                result.push_back(object->get<Transform>());
            }
        }
        return result;
    }
};

int checkRules()
{
    EXPECT(pointsForRow(0) == 40);
    EXPECT(pointsForRow(rows - 1) == 10);

    // Moves sideways inside the margins.
    constexpr float stepDown = 18.0F;
    March step = marchStep(100.0F, 500.0F, 1.0F, 50.0F, stepDown, 0.1F);
    EXPECT(step.dx == 5.0F && step.dy == 0.0F && step.direction == 1.0F);
    // Stops at the right margin, steps down and turns around.
    step = marchStep(300.0F, width - edgeMargin - 2.0F, 1.0F, 50.0F, stepDown, 0.1F);
    EXPECT(std::abs(step.dx - 2.0F) < 1e-4F && step.dy == stepDown && step.direction == -1.0F);
    // The same at the left margin.
    step = marchStep(edgeMargin + 1.0F, 400.0F, -1.0F, 50.0F, stepDown, 0.1F);
    EXPECT(std::abs(step.dx + 1.0F) < 1e-4F && step.dy == stepDown && step.direction == 1.0F);
    // A paused frame at the edge does not step down again.
    step = marchStep(300.0F, width - edgeMargin, 1.0F, 50.0F, stepDown, 0.0F);
    EXPECT(step.dx == 0.0F && step.dy == 0.0F && step.direction == 1.0F);

    // Faster as pests fall, and faster again in wave 2.
    const int total = rows * columns;
    const Difficulty& normal = difficultyFor(Level::Normal);
    EXPECT(marchSpeed(total, total, 1, normal) == normal.marchSpeed);
    EXPECT(marchSpeed(1, total, 1, normal) > marchSpeed(total / 2, total, 1, normal));
    EXPECT(marchSpeed(total, total, 2, normal) > marchSpeed(total, total, 1, normal));
    EXPECT(seedInterval(2, 0.5F, normal) < seedInterval(1, 0.5F, normal));

    // Easy is gentler than Normal, and Normal than Hard, on every count.
    const Difficulty& easy = difficultyFor(Level::Easy);
    const Difficulty& hard = difficultyFor(Level::Hard);
    EXPECT(easy.lives >= normal.lives && normal.lives >= hard.lives);
    EXPECT(easy.marchSpeed < normal.marchSpeed && normal.marchSpeed < hard.marchSpeed);
    EXPECT(easy.seedIntervalMin > normal.seedIntervalMin && normal.seedIntervalMin > hard.seedIntervalMin);
    EXPECT(easy.seedSpeed < normal.seedSpeed && normal.seedSpeed < hard.seedSpeed);
    EXPECT(easy.maxSeeds < normal.maxSeeds && normal.maxSeeds < hard.maxSeeds);
    EXPECT(easy.maxDrops > normal.maxDrops && normal.maxDrops > hard.maxDrops);
    // On Easy the umbrella is back almost at once; never longer than it is
    // open plus a few seconds.
    EXPECT(easy.umbrellaCooldown < normal.umbrellaCooldown && normal.umbrellaCooldown < hard.umbrellaCooldown);
    EXPECT(easy.umbrellaCooldown <= umbrellaSeconds);

    // A chord counts only when its keys went down within the window; the
    // umbrella allows a little longer.
    EXPECT(Arcade::pressedTogether({10.0, 10.15}));
    EXPECT(!Arcade::pressedTogether({10.0, 10.3}));
    EXPECT(Arcade::pressedTogether({10.0, 10.25}, umbrellaWindowSeconds));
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
    EXPECT(match.pestsAlive() == 0 && !match.canUp());
    EXPECT(!match.fire());
    match.start(Level::Easy);
    events.dispatch();
    EXPECT(match.state() == Match::State::Playing && match.lives() == difficultyFor(Level::Easy).lives);
    EXPECT(match.pestsAlive() == rows * columns);
    match.toTitle();
    EXPECT(match.state() == Match::State::Title && match.pestsAlive() == 0);
    return 0;
}

int checkStart()
{
    Harness h;
    EXPECT(h.match.world().objectCapacity() == objectCapacity);
    EXPECT(h.match.pestsAlive() == rows * columns);
    EXPECT(h.match.canUp());
    EXPECT(h.match.lives() == h.startLives());
    EXPECT(h.match.state() == Match::State::Playing);
    return 0;
}

int checkMarchAndPause()
{
    Harness h;
    const float startX = h.pests().front()->x;
    h.step(0.5);
    EXPECT(h.pests().front()->x > startX);

    // While paused, game time stands still: nothing marches.
    h.gameTime.togglePause();
    const float pausedX = h.pests().front()->x;
    h.step(0.5);
    EXPECT(h.pests().front()->x == pausedX);
    h.gameTime.togglePause();

    // Long enough to reach an edge: the formation steps down.
    const float startY = h.pests().front()->y;
    h.step(8.0);
    EXPECT(h.pests().front()->y > startY);
    return 0;
}

int checkSprayScores()
{
    Harness h;
    // Keep one drop in the air until the first pest is hit.
    for (int i = 0; i < 6 * loopHz && h.match.score() == 0; ++i) {
        if (h.match.dropsInFlight() == 0) {
            h.match.fire();
        }
        h.step(1.0 / loopHz);
    }
    // One pest sprayed, worth its row's points.
    EXPECT(h.match.score() >= pointsForRow(rows - 1) && h.match.score() <= pointsForRow(0));
    EXPECT(h.match.score() % 10 == 0);
    EXPECT(h.match.pestsAlive() == rows * columns - 1);
    return 0;
}

int checkSprayScoresOnce()
{
    Harness h;
    const ObjectId pest = h.match.world().findByTag("pest")->id();
    // The same pest twice, and the can, which cannot be sprayed.
    for (const ObjectId id : {pest, pest, h.match.can().id()}) {
        h.events.raise(Event(Events::Death).set("object", id).set("cause", "sprayed"));
    }
    h.events.dispatch();
    EXPECT(h.match.score() == pointsForRow(0));
    EXPECT(h.match.pestsAlive() == rows * columns - 1);
    EXPECT(h.match.canUp());
    return 0;
}

int checkLadybugLeaves()
{
    Harness h;
    for (int i = 0; i < 31 * loopHz && h.count("ladybug") == 0; ++i) {
        h.step(1.0 / loopHz);
    }
    EXPECT(h.count("ladybug") == 1);
    // Uneven frames, as on a real machine: it is removed past the far edge
    // rather than turned back by its path.
    h.step(8.0, true, 8'600'000);
    EXPECT(h.count("ladybug") == 0);
    return 0;
}

int checkDropLimitAndHoldToSpray()
{
    Harness h;
    // Holding Space calls fire() every frame; drops come sprayInterval apart.
    EXPECT(h.match.fire());
    EXPECT(!h.match.fire());
    h.step(sprayInterval + 0.01);
    EXPECT(h.match.fire());

    // At the level's limit, no more drops until one leaves.
    Harness full;
    for (int i = 1; i < full.match.difficulty().maxDrops; ++i) {
        full.parkedDrop();
    }
    EXPECT(full.match.fire());
    full.step(sprayInterval + 0.01);
    EXPECT(full.match.dropsInFlight() == full.match.difficulty().maxDrops);
    EXPECT(!full.match.fire());
    return 0;
}

int checkSeedCostsLifeAndRespawns()
{
    Harness h;
    // A seed during the respawn shield is blocked.
    h.seedOnCan();
    h.step(1.0 / loopHz, false);
    EXPECT(h.match.lives() == h.startLives() && h.match.seedsBlocked() == 1);
    EXPECT(h.match.message() == Match::Message::Blocked);

    h.step(respawnShieldSeconds);
    h.seedOnCan();
    h.step(1.0 / loopHz, false);
    EXPECT(h.match.lives() == h.startLives() - 1);
    EXPECT(!h.match.canUp());
    EXPECT(h.match.message() == Match::Message::Ouch && h.match.hitFlash() > 0.0F);

    // The SpawnEvent was raised with a delay on game time: pausing holds it.
    h.gameTime.togglePause();
    h.step(2.0);
    EXPECT(!h.match.canUp());
    h.gameTime.togglePause();
    h.step(respawnSeconds + 0.05);
    EXPECT(h.match.canUp());
    EXPECT(h.match.shieldSecondsLeft() > 0.0F);
    return 0;
}

int checkUmbrella()
{
    Harness h;
    h.step(respawnShieldSeconds + 0.1);
    EXPECT(h.match.openUmbrella());
    EXPECT(!h.match.openUmbrella());
    h.seedOnCan();
    h.step(1.0 / loopHz, false);
    EXPECT(h.match.lives() == h.startLives() && h.match.seedsBlocked() == 1);

    // Closed after umbrellaSeconds, then cooling down.
    h.step(umbrellaSeconds);
    EXPECT(!h.match.umbrellaOpen());
    EXPECT(!h.match.openUmbrella());
    h.seedOnCan();
    h.step(1.0 / loopHz, false);
    EXPECT(h.match.lives() == h.startLives() - 1);

    h.step(h.match.difficulty().umbrellaCooldown);
    EXPECT(h.match.canUp());
    EXPECT(h.match.umbrellaCooldownLeft() == 0.0F);
    EXPECT(h.match.openUmbrella());
    return 0;
}

int checkCanopyBlocksSeeds()
{
    Harness h(Level::Normal);
    h.step(respawnShieldSeconds + 0.1);
    // Closed: the canopy is not there, so a seed above the can is not stopped.
    EXPECT(!h.match.canopy().isActive());
    GameObject& passing = h.seedInCanopy();
    h.step(1.0 / loopHz, false);
    EXPECT(passing.isActive() && h.match.seedsBlocked() == 0);
    passing.setActive(false);

    // Open: stopped where it meets the canopy, before it reaches the can.
    EXPECT(h.match.openUmbrella());
    EXPECT(h.match.canopy().isActive());
    GameObject& stopped = h.seedInCanopy();
    h.step(1.0 / loopHz, false);
    EXPECT(!stopped.isActive());
    EXPECT(h.match.seedsBlocked() == 1 && h.match.message() == Match::Message::Blocked);
    EXPECT(h.match.lives() == h.startLives());

    // It follows the can.
    h.match.setMove(1.0F);
    h.step(0.3, false);
    h.match.setMove(0.0F);
    const Transform& can = *h.match.can().get<Transform>();
    const Transform& canopy = *h.match.canopy().get<Transform>();
    EXPECT(std::abs(canopy.x + canopyWidth * 0.5F - (can.x + canWidth * 0.5F)) < 0.01F);

    // After umbrellaSeconds it closes; trying again while it recharges says so.
    h.step(umbrellaSeconds);
    EXPECT(!h.match.canopy().isActive());
    EXPECT(!h.match.openUmbrella());
    EXPECT(h.match.message() == Match::Message::Recharging);
    return 0;
}

int checkWavesAndPool()
{
    Harness h;
    h.sprayEveryPest();
    EXPECT(h.match.pestsAlive() == 0);
    EXPECT(h.match.state() == Match::State::WaveCleared);
    EXPECT(h.match.score() == 8 * (40 + 30 + 20 + 10));
    // The bloom asks for more petals than the cosmetic budget allows.
    EXPECT(h.match.cosmeticsSkipped() > 0);
    EXPECT(h.match.world().objects().size() + gameplayReserve <= objectCapacity);

    // Wave 2 is built while the petals are still falling, and still fits:
    // the reserve kept its slots free.
    h.step(waveBreakSeconds + 0.05);
    EXPECT(h.match.state() == Match::State::Playing);
    EXPECT(h.match.wave() == 2);
    EXPECT(h.match.pestsAlive() == rows * columns);
    EXPECT(h.pests().front()->y >= formationTop + waveTwoDrop);
    EXPECT(h.match.fire());
    EXPECT(h.match.world().objects().size() <= objectCapacity);

    h.sprayEveryPest();
    EXPECT(h.match.state() == Match::State::Won);
    return 0;
}

int checkOverrun()
{
    Harness h;
    for (Transform* pest : h.pests()) {
        pest->y = gardenLineY - pestHeight + 2.0F;
    }
    h.step(1.0 / loopHz);
    EXPECT(h.match.state() == Match::State::Lost);
    EXPECT(h.match.lives() == 0);
    EXPECT(!h.match.canUp());
    return 0;
}

int checkRestartDropsStaleSpawn()
{
    Harness h;
    h.killCan();
    EXPECT(h.match.lives() == h.startLives() - 1);
    h.step(0.5);
    h.match.restart();
    h.events.dispatch();
    EXPECT(h.match.lives() == h.startLives() && h.match.canUp());
    EXPECT(h.match.pestsAlive() == rows * columns);

    // The first death's respawn, due now, belongs to the old match.
    h.killCan();
    h.step(0.6);
    EXPECT(!h.match.canUp());
    h.step(0.5);
    EXPECT(h.match.canUp());
    return 0;
}

} // namespace

int main()
{
    const int failures = checkRules() + checkTitle() + checkStart() + checkMarchAndPause() + checkSprayScores() +
                         checkSprayScoresOnce() + checkLadybugLeaves() + checkDropLimitAndHoldToSpray() +
                         checkSeedCostsLifeAndRespawns() + checkUmbrella() + checkCanopyBlocksSeeds() + checkWavesAndPool() + checkOverrun() +
                         checkRestartDropsStaleSpawn();
    if (failures != 0) {
        std::cerr << failures << " Garden Defense check(s) failed\n";
        return 1;
    }
    std::cout << "All Garden Defense checks passed\n";
    return 0;
}
