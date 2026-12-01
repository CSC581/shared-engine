#include "GardenDefenseRules.hpp"

#include <algorithm>

namespace GardenDefense {

namespace {

// Easy: a slow march, few slow seeds, 5 lives and room for 5 drops. Hard:
// the original tuning, fast and full of seeds.
constexpr Difficulty difficulties[levels] = {
    {"EASY", "SLOW PESTS, FEW SEEDS, 5 LIVES", 5, 26.0F, 1.5F, 12.0F, 2.4F, 4.0F, 130.0F, 2, 5, 1.5F},
    {"NORMAL", "A STEADY MARCH, 3 LIVES", 3, 34.0F, 2.0F, 15.0F, 1.5F, 2.8F, 165.0F, 4, 4, 3.0F},
    {"HARD", "FAST PESTS AND A RAIN OF SEEDS", 3, 42.0F, 3.0F, 18.0F, 0.8F, 1.8F, 205.0F, 8, 3, 5.0F},
};

constexpr bool withinLimits()
{
    for (const Difficulty& difficulty : difficulties) {
        if (difficulty.maxDrops > maxDropsLimit || difficulty.maxSeeds > maxSeedsLimit) {
            return false;
        }
    }
    return true;
}
static_assert(withinLimits(), "every level's drops and seeds must fit the pool reserve");

} // namespace

const Difficulty& difficultyFor(Level level)
{
    return difficulties[std::clamp(static_cast<int>(level), 0, levels - 1)];
}

int pointsForRow(int row)
{
    return 10 * (rows - std::clamp(row, 0, rows - 1));
}

Color pestColor(int row)
{
    switch (std::clamp(row, 0, rows - 1)) {
    case 0:
        return {150, 110, 230};
    case 1:
        return {120, 205, 90};
    default:
        return {240, 160, 70};
    }
}

March marchStep(float left, float right, float direction, float speed, float stepDown, float dt)
{
    // A paused frame must not step down again at an edge it already reached.
    if (dt <= 0.0F) {
        return {0.0F, 0.0F, direction};
    }
    March march{direction * speed * dt, 0.0F, direction};
    const float minX = edgeMargin;
    const float maxX = static_cast<float>(width) - edgeMargin;
    if (direction > 0.0F && right + march.dx >= maxX) {
        march.dx = std::max(0.0F, maxX - right);
        march.dy = stepDown;
        march.direction = -1.0F;
    } else if (direction < 0.0F && left + march.dx <= minX) {
        march.dx = std::min(0.0F, minX - left);
        march.dy = stepDown;
        march.direction = 1.0F;
    }
    return march;
}

float marchSpeed(int alive, int total, int wave, const Difficulty& difficulty)
{
    const float fallen = total > 0 ? 1.0F - static_cast<float>(std::clamp(alive, 0, total)) / total : 0.0F;
    const float speed = difficulty.marchSpeed * (1.0F + difficulty.speedUp * fallen);
    return wave >= 2 ? speed * waveTwoSpeedUp : speed;
}

float seedInterval(int wave, float unit, const Difficulty& difficulty)
{
    const float seconds = difficulty.seedIntervalMin +
                          (difficulty.seedIntervalMax - difficulty.seedIntervalMin) * std::clamp(unit, 0.0F, 1.0F);
    return wave >= 2 ? seconds * 0.8F : seconds;
}

} // namespace GardenDefense
