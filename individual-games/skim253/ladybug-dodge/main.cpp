// Ladybug Dodge: survive as long as possible while bugs fly in from the edges.
// WASD moves, the diagonal pairs are engine input chords, Shift sprints.
// The blue item makes the ladybug fire beams in 8 directions for 5 s.
#include "LadybugDodge.hpp"

#include "Components.hpp"
#include "Engine.hpp"
#include "Game.hpp"

#include <SDL3/SDL.h>

#include <exception>
#include <iostream>
#include <random>

namespace {

class LadybugDodgeGame final : public Game {
public:
    explicit LadybugDodgeGame(Engine& engine)
        : dodge_(engine.events(), std::random_device{}())
    {
        for (const InputChord& chord : ladybug::movementChords()) {
            engine.registerChord(chord.name, chord.keys);
        }
    }

    void handleInput(Engine& engine) override
    {
        if (Input::isKeyJustPressed(SDL_SCANCODE_ESCAPE)) engine.quit();
    }

    void update(float, Engine&) override {}
    void update(const FrameTime& time, Engine&) override { dodge_.step(time); }

    void render(SDL_Renderer* renderer) const override
    {
        renderWorld(renderer, dodge_.world());
        drawSpots(renderer);

        SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
        SDL_RenderDebugTextFormat(renderer, 12.0F, 12.0F, "Time: %.1f s   Beam: %.1f s   Kills: %zu",
                                  dodge_.survivalSeconds(), dodge_.powerSecondsLeft(), dodge_.kills());
        SDL_RenderDebugTextFormat(renderer, 12.0F, 28.0F,
                                  "Enemies active %zu  spawned %zu  removed %zu  pool %zu/%zu",
                                  dodge_.activeEnemies(), dodge_.spawnedEnemies(), dodge_.removedEnemies(),
                                  dodge_.world().objects().size(), dodge_.world().objectCapacity());

        if (dodge_.isGameOver()) {
            SDL_RenderDebugText(renderer, 340.0F, 270.0F, "GAME OVER");
            SDL_RenderDebugTextFormat(renderer, 260.0F, 290.0F, "You survived %.1f s, %zu kills",
                                      dodge_.survivalSeconds(), dodge_.kills());
            SDL_RenderDebugText(renderer, 270.0F, 310.0F, "R: restart    Esc: quit");
        }
    }

private:
    // Black head and spots on top of the red player square.
    void drawSpots(SDL_Renderer* renderer) const
    {
        const Transform& p = dodge_.player();
        const float s = p.width;
        const SDL_FRect marks[] = {
            {p.x, p.y, s, s * 0.25F},                          // head
            {p.x + s * 0.47F, p.y, s * 0.06F, s},              // wing line
            {p.x + s * 0.15F, p.y + s * 0.40F, s * 0.2F, s * 0.2F},
            {p.x + s * 0.65F, p.y + s * 0.40F, s * 0.2F, s * 0.2F},
            {p.x + s * 0.15F, p.y + s * 0.72F, s * 0.2F, s * 0.2F},
            {p.x + s * 0.65F, p.y + s * 0.72F, s * 0.2F, s * 0.2F},
        };
        SDL_SetRenderDrawColor(renderer, 15, 15, 15, 255);
        SDL_RenderFillRects(renderer, marks, 6);
    }

    ladybug::LadybugDodge dodge_;
};

} // namespace

int main()
{
    try {
        Engine engine("Ladybug Dodge", static_cast<int>(ladybug::kArenaWidth),
                      static_cast<int>(ladybug::kArenaHeight));
        engine.setClearColor(70, 140, 70);
        LadybugDodgeGame game(engine);
        engine.run(game);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
