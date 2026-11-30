#include "PirateCannonsRules.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace PirateCannons {

namespace {

constexpr float degrees = 3.14159265F / 180.0F;

// Easy: a shaky captain in calm seas, and no kraken. Hard: a sharpshooter
// who barely misses after a few shots, in strong wind, and less room to dodge.
constexpr Difficulty difficulties[levels] = {
    {"EASY", "CALM SEAS, A SHAKY CAPTAIN", 190.0F, 30.0F, 45.0F, 35.0F, 160.0F, false},
    {"NORMAL", "STEADY HANDS, TRICKY WINDS, A KRAKEN", 140.0F, 35.0F, 20.0F, 60.0F, 110.0F, true},
    {"HARD", "A SHARPSHOOTER IN A GALE", 100.0F, 40.0F, 6.0F, 80.0F, 70.0F, true},
};

} // namespace

const Difficulty& difficultyFor(Level level)
{
    return difficulties[std::clamp(static_cast<int>(level), 0, levels - 1)];
}

AmmoStats ammoStats(Ammo ammo)
{
    switch (ammo) {
    case Ammo::Heavy:
        return {"HEAVY", gravity * 1.4F, 2};
    case Ammo::Skipper:
        return {"SKIPPER", gravity, 1};
    case Ammo::Round:
        break;
    }
    return {"ROUND", gravity, 1};
}

float startShipX(Side side)
{
    return side == Side::Player ? playerShipX : cpuShipX;
}

Rect shipBounds(Side side)
{
    return {startShipX(side), shipY, shipWidth, shipHeight};
}

Rect islandBounds()
{
    return {islandX, islandY, islandWidth, islandHeight};
}

float muzzleX(Side side, float shipX)
{
    return side == Side::Player ? shipX + shipWidth - 24.0F : shipX + 24.0F - ballSize;
}

float muzzleY()
{
    return shipY - ballSize - 2.0F;
}

Velocity launchVelocity(Shot shot, Side shooter)
{
    const float speed = shot.power;
    const float facing = shooter == Side::Player ? 1.0F : -1.0F;
    return {facing * speed * std::cos(shot.angle * degrees), -speed * std::sin(shot.angle * degrees)};
}

Shot clampShot(Shot shot)
{
    return {std::clamp(shot.angle, minAngle, maxAngle), std::clamp(shot.power, minPower, maxPower)};
}

Flight simulate(float x, float y, Velocity velocity, float wind, float stopY, float dt)
{
    const Rect island = islandBounds();
    // Long enough for any flight across the screen; off-screen ends it early.
    for (int step = 0; step < 4000; ++step) {
        velocity.x += wind * dt;
        velocity.y += gravity * dt;
        x += velocity.x * dt;
        y += velocity.y * dt;
        if (Collision::intersects({x, y, ballSize, ballSize}, island)) {
            return {x, y, true};
        }
        if ((velocity.y > 0.0F && y + ballSize >= stopY) || x < -200.0F || x > width + 200.0F) {
            break;
        }
    }
    return {x, y, false};
}

Shot aimAt(Side shooter, float shipX, float targetX, float wind)
{
    Shot best;
    float bestMiss = std::numeric_limits<float>::max();
    for (float angle = 20.0F; angle <= 75.0F; angle += 1.0F) {
        for (float power = minPower; power <= maxPower; power += 10.0F) {
            const Shot shot{angle, power};
            const Flight flight =
                simulate(muzzleX(shooter, shipX), muzzleY(), launchVelocity(shot, shooter), wind, shipY + 8.0F);
            const float miss = std::abs(flight.x + ballSize * 0.5F - targetX);
            if (!flight.hitIsland && miss < bestMiss) {
                bestMiss = miss;
                best = shot;
            }
        }
    }
    return best;
}

float aimError(int misses, const Difficulty& difficulty)
{
    return std::max(difficulty.minError,
                    difficulty.startError - difficulty.errorShrink * static_cast<float>(std::max(misses, 0)));
}

float rollWind(float unit, float maxWind)
{
    return maxWind * (2.0F * std::clamp(unit, 0.0F, 1.0F) - 1.0F);
}

} // namespace PirateCannons
