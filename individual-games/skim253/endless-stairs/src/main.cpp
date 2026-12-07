// Endless Stairs: climb an endless staircase one stair at a time.
// A/D turn, Space climbs, A+Space / D+Space are engine input chords.
#include "EndlessStairs.hpp"

#include "Components.hpp"
#include "Engine.hpp"
#include "Game.hpp"

#include <SDL3/SDL.h>

#include <exception>
#include <iostream>
#include <random>

namespace {

class EndlessStairsGame final : public Game {
public:
    explicit EndlessStairsGame(Engine& engine)
        : stairs_(engine.events(), std::random_device{}())
    {
        for (const InputChord& chord : stairs::climbChords()) {
            engine.registerChord(chord.name, chord.keys);
        }
    }

    void handleInput(Engine& engine) override
    {
        if (Input::isKeyJustPressed(SDL_SCANCODE_ESCAPE)) engine.quit();
    }

    void update(float, Engine&) override {}
    void update(const FrameTime& time, Engine&) override { stairs_.step(time); }

    void render(SDL_Renderer* renderer) const override
    {
        renderWorld(renderer, stairs_.world(), 0.0F, stairs_.cameraY());
        drawEyes(renderer);

        SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
        SDL_RenderDebugTextFormat(renderer, 12.0F, 12.0F, "Score: %lld",
                                  static_cast<long long>(stairs_.score()));
        SDL_RenderDebugTextFormat(renderer, 12.0F, 28.0F, "Stairs kept %zu  [%lld..%lld]  pool %zu/%zu",
                                  stairs_.stairs().size(), static_cast<long long>(stairs_.lowestStair()),
                                  static_cast<long long>(stairs_.highestStair()),
                                  stairs_.world().objects().size(), stairs_.world().objectCapacity());
        SDL_RenderDebugText(renderer, 12.0F, 620.0F, "A/D turn  Space climb  A+Space / D+Space");

        if (stairs_.isGameOver()) {
            SDL_RenderDebugText(renderer, 204.0F, 280.0F, "GAME OVER");
            SDL_RenderDebugTextFormat(renderer, 172.0F, 300.0F, "You climbed %lld",
                                      static_cast<long long>(stairs_.score()));
            SDL_RenderDebugText(renderer, 148.0F, 320.0F, "R: restart   Esc: quit");
        }
    }

private:
    // Two eyes on the side the player faces.
    void drawEyes(SDL_Renderer* renderer) const
    {
        const Transform& p = stairs_.player();
        const float s = p.width;
        const float y = p.y - stairs_.cameraY() + s * 0.25F;
        const float x = stairs_.facing() == stairs::Facing::Right ? p.x + s * 0.5F : p.x + s * 0.1F;
        const SDL_FRect eyes[] = {
            {x, y, s * 0.15F, s * 0.2F},
            {x + s * 0.25F, y, s * 0.15F, s * 0.2F},
        };
        SDL_SetRenderDrawColor(renderer, 20, 20, 30, 255);
        SDL_RenderFillRects(renderer, eyes, 2);
    }

    stairs::EndlessStairs stairs_;
};

} // namespace

int main()
{
    try {
        Engine engine("Endless Stairs", static_cast<int>(stairs::kScreenWidth),
                      static_cast<int>(stairs::kScreenHeight));
        engine.setClearColor(40, 50, 90);
        EndlessStairsGame game(engine);
        engine.run(game);
    } catch (const std::exception& error) {
        std::cerr << "Endless Stairs failed: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
