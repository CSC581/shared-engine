#pragma once

#include "ArcadeParts.hpp"
#include "EventManager.hpp"
#include "FrameTime.hpp"
#include "Game.hpp"
#include "GardenDefenseMatch.hpp"

#include <cstdint>
#include <unordered_set>
#include <vector>

class Engine;

// The window side of Garden Defense: the start screen, input through
// InputEvents and the umbrella chord, pause, the pool counter and all
// drawing. The rules live in GardenDefense::Match.
class GardenDefenseGame final : public Game {
public:
    GardenDefenseGame(Engine& engine, std::uint32_t seed);
    ~GardenDefenseGame() override;

    GardenDefenseGame(const GardenDefenseGame&) = delete;
    GardenDefenseGame& operator=(const GardenDefenseGame&) = delete;

    void handleInput(Engine& engine) override;
    void update(float deltaTime, Engine& engine) override;
    void update(const FrameTime& time, Engine& engine) override;
    void render(SDL_Renderer* renderer) const override;

private:
    void onInput(const Event& event);
    bool held(int scancode) const;
    void drawGarden(SDL_Renderer* renderer) const;
    void drawPests(SDL_Renderer* renderer) const;
    void drawCan(SDL_Renderer* renderer) const;
    void drawHud(SDL_Renderer* renderer) const;
    void drawTitle(SDL_Renderer* renderer) const;

    Engine& engine_;
    GardenDefense::Match match_;
    std::vector<EventManager::SubscriptionId> subscriptions_;
    std::unordered_set<int> heldKeys_;
    bool paused_ = false;
    bool showPool_ = false;
    // The level highlighted on the start screen.
    int titleChoice_ = static_cast<int>(GardenDefense::Level::Easy);
    // Real time, for blinking that keeps going while paused.
    double realSeconds_ = 0.0;
    // Until this real time, a tip that Left and Right were pressed too far
    // apart to open the umbrella.
    double tooSlowUntil_ = 0.0;
    // This frame, Left + Right (or A + D) ended up held without the umbrella
    // chord, because the second key went down outside the chord window.
    bool umbrellaMissed_ = false;
    Arcade::FramePacer pacer_{GardenDefense::loopHz};
};
