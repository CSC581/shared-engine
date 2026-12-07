#include "PirateCannonsRules.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <random>

namespace PirateCannons {

namespace {

constexpr float degrees = 3.14159265F / 180.0F;

// Easy: a shaky captain in calm seas with plenty of room to dodge. Hard: a
// sharpshooter who barely misses after a few shots, in strong wind.
constexpr Difficulty difficulties[levels] = {
    {"EASY", "CALM SEAS, A SHAKY CAPTAIN", 190.0F, 30.0F, 45.0F, 35.0F, 160.0F},
    {"NORMAL", "STEADY HANDS, TRICKY WINDS", 140.0F, 35.0F, 20.0F, 60.0F, 110.0F},
    {"HARD", "A SHARPSHOOTER IN A GALE", 100.0F, 40.0F, 6.0F, 80.0F, 70.0F},
};

int cellIndex(int column, int row)
{
    return row * terrainColumns + column;
}

} // namespace

const Difficulty& difficultyFor(Level level)
{
    return difficulties[std::clamp(static_cast<int>(level), 0, levels - 1)];
}

float startShipX(Side side)
{
    return side == Side::Left ? leftShipX : rightShipX;
}

float laneMin(Side side)
{
    return side == Side::Left ? leftLaneMin : rightLaneMin;
}

float laneMax(Side side)
{
    return side == Side::Left ? leftLaneMax : rightLaneMax;
}

float muzzleX(Side side, float shipX)
{
    return side == Side::Left ? shipX + shipWidth - 24.0F : shipX + 24.0F - ballSize;
}

float muzzleY()
{
    return shipY - ballSize - 2.0F;
}

Velocity launchVelocity(Shot shot, Side shooter)
{
    const float speed = shot.power;
    const float facing = shooter == Side::Left ? 1.0F : -1.0F;
    return {facing * speed * std::cos(shot.angle * degrees), -speed * std::sin(shot.angle * degrees)};
}

Shot clampShot(Shot shot)
{
    return {std::clamp(shot.angle, minAngle, maxAngle), std::clamp(shot.power, minPower, maxPower)};
}

Terrain Terrain::generate(std::uint32_t seed)
{
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> unit(0.0F, 1.0F);
    Terrain terrain;
    const float middle = static_cast<float>(terrainColumns - 1) * 0.5F;
    for (int column = 0; column < terrainColumns; ++column) {
        // Tallest in the middle, falling away to either side, roughened.
        const float distance = std::abs(static_cast<float>(column) - middle);
        float rise = static_cast<float>(terrainRows) - 0.75F * distance + 2.5F * (unit(rng) - 0.5F);
        // A few stretches of open water away from the island.
        if (distance > 3.0F && unit(rng) < 0.18F) {
            rise = 0.0F;
        }
        const int top = std::clamp(static_cast<int>(std::lround(rise)), 0, terrainRows);
        for (int row = 0; row < top; ++row) {
            terrain.set(column, row, true);
        }
    }
    return terrain;
}

bool Terrain::solid(int column, int row) const
{
    if (column < 0 || column >= terrainColumns || row < 0 || row >= terrainRows) {
        return false;
    }
    return cells_[static_cast<std::size_t>(cellIndex(column, row))];
}

void Terrain::set(int column, int row, bool solid)
{
    if (column >= 0 && column < terrainColumns && row >= 0 && row < terrainRows) {
        cells_[static_cast<std::size_t>(cellIndex(column, row))] = solid;
    }
}

int Terrain::count() const
{
    return static_cast<int>(std::count(cells_.begin(), cells_.end(), true));
}

Rect Terrain::cellBounds(int column, int row) const
{
    return {terrainLeft + cellSize * static_cast<float>(column), seaY - cellSize * static_cast<float>(row + 1), cellSize,
            cellSize};
}

bool Terrain::solidAt(float x, float y) const
{
    if (x < terrainLeft || y > seaY) {
        return false;
    }
    return solid(static_cast<int>((x - terrainLeft) / cellSize), static_cast<int>((seaY - y) / cellSize));
}

bool Terrain::overlaps(const Rect& box) const
{
    // A ball is smaller than a cell, so its corners cannot all miss a cell
    // it overlaps.
    return solidAt(box.x, box.y) || solidAt(box.x + box.width, box.y) || solidAt(box.x, box.y + box.height) ||
           solidAt(box.x + box.width, box.y + box.height);
}

std::vector<std::pair<int, int>> Terrain::carve(float x, float y, float radius)
{
    std::vector<std::pair<int, int>> cleared;
    for (int column = 0; column < terrainColumns; ++column) {
        for (int row = 0; row < terrainRows; ++row) {
            if (!solid(column, row)) {
                continue;
            }
            const Rect cell = cellBounds(column, row);
            const float dx = cell.x + cellSize * 0.5F - x;
            const float dy = cell.y + cellSize * 0.5F - y;
            if (dx * dx + dy * dy <= radius * radius) {
                set(column, row, false);
                cleared.emplace_back(column, row);
            }
        }
    }
    return cleared;
}

Flight simulate(float x, float y, Velocity velocity, float wind, float stopY, const Terrain& terrain, float dt)
{
    // Long enough for any flight across the screen; off-screen ends it early.
    for (int step = 0; step < 4000; ++step) {
        velocity.x += wind * dt;
        velocity.y += gravity * dt;
        x += velocity.x * dt;
        y += velocity.y * dt;
        if (terrain.overlaps({x, y, ballSize, ballSize})) {
            return {x, y, true};
        }
        if ((velocity.y > 0.0F && y + ballSize >= stopY) || x < -200.0F || x > width + 200.0F) {
            break;
        }
    }
    return {x, y, false};
}

Shot aimAt(Side shooter, float shipX, float targetX, float wind, const Terrain& terrain)
{
    Shot clear;
    Shot blocked;
    float clearMiss = std::numeric_limits<float>::max();
    float blockedMiss = std::numeric_limits<float>::max();
    for (float angle = 20.0F; angle <= 75.0F; angle += 1.0F) {
        for (float power = minPower; power <= maxPower; power += 10.0F) {
            const Shot shot{angle, power};
            const Flight flight = simulate(muzzleX(shooter, shipX), muzzleY(), launchVelocity(shot, shooter), wind,
                                           shipY + 8.0F, terrain);
            const float miss = std::abs(flight.x + ballSize * 0.5F - targetX);
            if (!flight.hitRock && miss < clearMiss) {
                clearMiss = miss;
                clear = shot;
            } else if (flight.hitRock && miss < blockedMiss) {
                blockedMiss = miss;
                blocked = shot;
            }
        }
    }
    return clearMiss < std::numeric_limits<float>::max() ? clear : blocked;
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
