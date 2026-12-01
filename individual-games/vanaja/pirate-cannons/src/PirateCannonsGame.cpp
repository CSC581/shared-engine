#include "PirateCannonsGame.hpp"

#include "ArcadeDraw.hpp"
#include "Components.hpp"
#include "Engine.hpp"
#include "PirateCannonsRules.hpp"
#include "TimeUnits.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace {

using namespace PirateCannons;

constexpr Color sky{70, 110, 160};
constexpr Color cream{245, 236, 210};
constexpr Color dim{170, 180, 190};
constexpr Color ink{20, 20, 26};
constexpr Color hull{110, 70, 40};
constexpr Color hullDark{70, 45, 28};
constexpr Color sail{235, 228, 205};
constexpr Color rock{120, 112, 100};
constexpr Color rockDark{100, 93, 84};
constexpr Color rockLight{158, 150, 136};
constexpr Color moss{90, 140, 80};
constexpr Color water{30, 70, 120};
constexpr Color crest{150, 200, 235};
constexpr Color ready{130, 220, 120};
constexpr Color alert{240, 110, 90};
constexpr float degrees = 3.14159265F / 180.0F;
// The start screen's last choice is two players; the others are levels.
constexpr int twoPlayerChoice = levels;

using Arcade::rect;
using Arcade::shade;
using Arcade::text;

constexpr float screenWidth = static_cast<float>(width);

void centeredText(SDL_Renderer* renderer, float y, const std::string& message, Color color)
{
    Arcade::centeredText(renderer, screenWidth, y, message, color);
}

void notice(SDL_Renderer* renderer, float y, const std::string& message, Color box, Color color)
{
    Arcade::notice(renderer, screenWidth, y, message, box, color);
}

const char* outcomeText(Match::Outcome outcome)
{
    switch (outcome) {
    case Match::Outcome::Hit:
        return "DIRECT HIT!";
    case Match::Outcome::Blast:
        return "BOOM!";
    case Match::Outcome::Splash:
        return "SPLASH";
    case Match::Outcome::Gull:
        return "SQUAWK! A GULL GOT IN THE WAY";
    case Match::Outcome::Miss:
        return "MISS";
    case Match::Outcome::None:
        break;
    }
    return "";
}

} // namespace

PirateCannonsGame::PirateCannonsGame(Engine& engine, std::uint32_t seed)
    : engine_(engine), match_(engine.events(), seed)
{
    engine.setClearColor(sky);
    // Left and Right alone set the power and Space fires; all three pressed
    // together fire the chain shot instead.
    engine.registerChord("chain-shot", {SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_SPACE});
    subscriptions_.push_back(engine.events().subscribe(Events::Input, [this](const Event& event) { onInput(event); }));
}

PirateCannonsGame::~PirateCannonsGame()
{
    for (const EventManager::SubscriptionId id : subscriptions_) {
        engine_.events().unsubscribe(id);
    }
}

bool PirateCannonsGame::held(int scancode) const
{
    return heldKeys_.count(scancode) != 0;
}

double PirateCannonsGame::pressedAt(int scancode) const
{
    const auto it = pressedAt_.find(scancode);
    return it == pressedAt_.end() ? 0.0 : it->second;
}

const char* PirateCannonsGame::name(Side side) const
{
    if (match_.mode() == Mode::TwoPlayers) {
        return side == Side::Left ? "PLAYER 1" : "PLAYER 2";
    }
    return side == Side::Left ? "YOU" : "THE CPU";
}

void PirateCannonsGame::onInput(const Event& event)
{
    if (event.origin != 0) {
        return;
    }
    const std::string kind = event.getOr<std::string>("kind", "");
    const bool pressed = event.getOr<std::string>("state", "") == "pressed";
    if (kind == "chord") {
        // Key events come before chord events in a frame, so all three press
        // times are recorded. A Space still held from the last shot is not
        // part of a chord.
        if (pressed && !paused_ && event.getOr<std::string>("name", "") == "chain-shot" &&
            Arcade::pressedTogether({pressedAt(SDL_SCANCODE_LEFT), pressedAt(SDL_SCANCODE_RIGHT),
                                     pressedAt(SDL_SCANCODE_SPACE)}) &&
            match_.fire(true)) {
            // The Space that started the chord is not also a plain shot.
            spaceQueued_ = false;
        }
        return;
    }
    if (kind != "key") {
        return;
    }
    const auto key = static_cast<int>(event.getOr<std::int64_t>("key", -1));
    if (!pressed) {
        heldKeys_.erase(key);
        return;
    }
    heldKeys_.insert(key);
    pressedAt_[key] = static_cast<double>(engine_.realTime().now()) / static_cast<double>(kNsPerSec);

    if (match_.state() == Match::State::Title) {
        // The start screen: Up/Down pick one player at a level, or two
        // players; Space or Enter sets sail.
        if (key == SDL_SCANCODE_UP || key == SDL_SCANCODE_DOWN) {
            titleChoice_ = (titleChoice_ + (key == SDL_SCANCODE_UP ? twoPlayerChoice : 1)) % (twoPlayerChoice + 1);
        } else if (key == SDL_SCANCODE_SPACE || key == SDL_SCANCODE_RETURN) {
            if (titleChoice_ == twoPlayerChoice) {
                match_.start(Mode::TwoPlayers, Level::Normal);
            } else {
                match_.start(Mode::VsComputer, static_cast<Level>(titleChoice_));
            }
        } else if (key == SDL_SCANCODE_ESCAPE) {
            engine_.quit();
        }
        return;
    }

    switch (key) {
    case SDL_SCANCODE_ESCAPE:
        engine_.quit();
        break;
    case SDL_SCANCODE_P:
        engine_.gameTime().togglePause();
        paused_ = engine_.gameTime().isPaused();
        spaceQueued_ = false;
        break;
    case SDL_SCANCODE_F3:
        showPool_ = !showPool_;
        break;
    case SDL_SCANCODE_SPACE:
        spaceQueued_ = !paused_;
        break;
    case SDL_SCANCODE_R:
        // Back to the start screen; against the computer, one level up after
        // a win.
        if (!paused_ && match_.state() == Match::State::MatchOver) {
            if (match_.mode() == Mode::VsComputer) {
                const bool won = match_.points(Side::Left) > match_.points(Side::Right);
                titleChoice_ = std::min(static_cast<int>(match_.level()) + (won ? 1 : 0), levels - 1);
            }
            match_.toTitle();
        }
        break;
    default:
        break;
    }
}

void PirateCannonsGame::handleInput(Engine& engine)
{
    // Input arrives as InputEvents (onInput); this only paces the loop.
    pacer_.wait(engine.realTime());
}

void PirateCannonsGame::update(float deltaTime, Engine& engine)
{
    update(FrameTime{static_cast<double>(deltaTime), engine.gameTime().now()}, engine);
}

void PirateCannonsGame::update(const FrameTime& time, Engine& engine)
{
    paused_ = engine.gameTime().isPaused();
    realSeconds_ = static_cast<double>(engine.realTime().now()) / static_cast<double>(kNsPerSec);
    // Whoever's turn it is aims with the arrows; whoever is under fire
    // steers with A/D.
    const float angleAxis = (held(SDL_SCANCODE_UP) ? 1.0F : 0.0F) - (held(SDL_SCANCODE_DOWN) ? 1.0F : 0.0F);
    const float powerAxis = (held(SDL_SCANCODE_RIGHT) ? 1.0F : 0.0F) - (held(SDL_SCANCODE_LEFT) ? 1.0F : 0.0F);
    match_.adjustAim(angleAxis, powerAxis, static_cast<float>(time.dtSeconds));
    match_.steer((held(SDL_SCANCODE_D) ? 1.0F : 0.0F) - (held(SDL_SCANCODE_A) ? 1.0F : 0.0F));
    // A queued Space fires a plain shot once Left and Right can no longer
    // join it in a chord: after the chord window, or at once if both are
    // already held (this frame's chord event has then been decided).
    const bool chordDecided = held(SDL_SCANCODE_LEFT) && held(SDL_SCANCODE_RIGHT);
    if (spaceQueued_ && (chordDecided || realSeconds_ - pressedAt(SDL_SCANCODE_SPACE) >= Arcade::chordWindowSeconds)) {
        match_.fire(false);
        spaceQueued_ = false;
    }
    match_.update(time);
}

void PirateCannonsGame::render(SDL_Renderer* renderer) const
{
    drawScenery(renderer);
    drawRocks(renderer);
    drawShip(renderer, Side::Left);
    drawShip(renderer, Side::Right);
    // Drawn over the hulls, so a sinking ship goes under.
    drawSea(renderer);
    drawGulls(renderer);
    drawBlasts(renderer);
    // Cannonballs, splinters, splashes and rock chips: plain coloured boxes.
    renderWorld(renderer, match_.world());
    drawAim(renderer);
    if (match_.state() == Match::State::Title) {
        drawTitle(renderer);
        return;
    }
    drawHud(renderer);
    if (showPool_) {
        Arcade::poolCounter(renderer, 16.0F, 40.0F, match_.world(), gameplayReserve, match_.cosmeticsSkipped());
    }
}

void PirateCannonsGame::drawScenery(SDL_Renderer* renderer) const
{
    rect(renderer, 820.0F, 70.0F, 44.0F, 44.0F, {250, 220, 140});
    rect(renderer, 812.0F, 78.0F, 60.0F, 28.0F, {250, 220, 140});
    for (const float x : {120.0F, 380.0F, 640.0F}) {
        rect(renderer, x, 60.0F + std::fmod(x, 50.0F), 90.0F, 16.0F, {200, 215, 235});
        rect(renderer, x + 18.0F, 50.0F + std::fmod(x, 50.0F), 50.0F, 14.0F, {200, 215, 235});
    }
}

// Each rock block, shaded in a checker so the blocks read as stones, with a
// light, mossy top where nothing is stacked above it.
void PirateCannonsGame::drawRocks(SDL_Renderer* renderer) const
{
    const Terrain& terrain = match_.terrain();
    for (int column = 0; column < terrainColumns; ++column) {
        for (int row = 0; row < terrainRows; ++row) {
            if (!terrain.solid(column, row)) {
                continue;
            }
            const Rect cell = terrain.cellBounds(column, row);
            rect(renderer, cell.x, cell.y, cell.width, cell.height, (column + row) % 2 == 0 ? rock : rockDark);
            rect(renderer, cell.x + 3.0F, cell.y + 4.0F, 5.0F, 3.0F, rockLight);
            if (!terrain.solid(column, row + 1)) {
                rect(renderer, cell.x, cell.y, cell.width, 4.0F, rockLight);
                rect(renderer, cell.x + 2.0F, cell.y, cell.width - 8.0F, 2.0F, moss);
            }
        }
    }
}

void PirateCannonsGame::drawShip(SDL_Renderer* renderer, Side side) const
{
    const bool sinking = match_.sinking(side);
    const float x = match_.shipX(side);
    const float y = shipY + (sinking ? 60.0F * match_.sinkProgress() : 0.0F);
    const bool facingRight = side == Side::Left;

    // Hull, rail and the stern cabin.
    rect(renderer, x, y + 14.0F, shipWidth, 18.0F, hull);
    rect(renderer, x + 8.0F, y + 32.0F, shipWidth - 16.0F, 10.0F, hull);
    rect(renderer, x, y + 12.0F, shipWidth, 3.0F, hullDark);
    rect(renderer, facingRight ? x + 4.0F : x + shipWidth - 26.0F, y, 22.0F, 13.0F, hullDark);
    // Mast, sail and flag: blue on the left; on the right black for the
    // computer, red for a second player.
    const float mastX = x + shipWidth * 0.5F - 2.0F;
    rect(renderer, mastX, y - 52.0F, 4.0F, 66.0F, hullDark);
    rect(renderer, mastX - 18.0F, y - 46.0F, 40.0F, 34.0F, sail);
    const Color flag = facingRight                         ? Color{60, 110, 220}
                       : match_.mode() == Mode::TwoPlayers ? Color{200, 50, 50}
                                                           : ink;
    rect(renderer, facingRight ? mastX + 4.0F : mastX - 16.0F, y - 52.0F, 16.0F, 10.0F, flag);
    if (!facingRight && match_.mode() == Mode::VsComputer) {
        rect(renderer, mastX - 10.0F, y - 49.0F, 4.0F, 4.0F, cream);
    }

    // The cannon points along this side's aim.
    if (!sinking) {
        const Shot& shot = match_.shot(side);
        const float pivotX = muzzleX(side, x) + ballSize * 0.5F;
        const float pivotY = muzzleY() + ballSize * 0.5F + 6.0F;
        const float dx = (facingRight ? 1.0F : -1.0F) * std::cos(shot.angle * degrees);
        const float dy = -std::sin(shot.angle * degrees);
        for (int i = 0; i < 6; ++i) {
            const float step = 3.0F * static_cast<float>(i);
            rect(renderer, pivotX + dx * step - 3.0F, pivotY + dy * step - 3.0F, 6.0F, 6.0F, ink);
        }
    }
}

void PirateCannonsGame::drawSea(SDL_Renderer* renderer) const
{
    rect(renderer, 0.0F, seaY, static_cast<float>(width), height - seaY, water);
    const float drift = static_cast<float>(std::fmod(realSeconds_ * 30.0, 48.0));
    for (float x = -48.0F + drift; x < static_cast<float>(width); x += 48.0F) {
        rect(renderer, x, seaY, 20.0F, 3.0F, crest);
        rect(renderer, x + 24.0F, seaY + 26.0F, 14.0F, 2.0F, crest);
    }
}

void PirateCannonsGame::drawGulls(SDL_Renderer* renderer) const
{
    const bool wingsUp = std::fmod(realSeconds_, 0.4) < 0.2;
    for (const auto& object : match_.world().objects()) {
        if (!object->isActive() || object->tag() != "gull") {
            continue;
        }
        const Transform& t = *object->get<Transform>();
        const float wingY = wingsUp ? t.y : t.y + 5.0F;
        rect(renderer, t.x, wingY, 9.0F, 3.0F, cream);
        rect(renderer, t.x + 13.0F, wingY, 9.0F, 3.0F, cream);
        rect(renderer, t.x + 8.0F, t.y + 4.0F, 6.0F, 5.0F, cream);
        rect(renderer, t.x + 14.0F, t.y + 5.0F, 3.0F, 2.0F, {240, 170, 60});
    }
}

// A blast: a fireball that grows and fades, drawn as horizontal strips of a
// circle.
void PirateCannonsGame::drawBlasts(SDL_Renderer* renderer) const
{
    for (const Match::Blast& blast : match_.blasts()) {
        const float life = std::min(blast.age / 0.5F, 1.0F);
        const float radius = blastRadius * (0.4F + 0.6F * life);
        const auto alpha = static_cast<std::uint8_t>(230.0F * (1.0F - life));
        for (float dy = -radius; dy < radius; dy += 2.0F) {
            const float half = std::sqrt(std::max(0.0F, radius * radius - dy * dy));
            shade(renderer, blast.x - half, blast.y + dy, 2.0F * half, 2.0F,
                  std::abs(dy) < radius * 0.5F ? Color{255, 225, 120} : Color{240, 130, 50}, alpha);
        }
    }
}

// Dots along the launch direction, longer with more power. The flight
// itself is left for the player to judge, wind and all.
void PirateCannonsGame::drawAim(SDL_Renderer* renderer) const
{
    if (match_.state() != Match::State::Aiming) {
        return;
    }
    const Side side = match_.turn();
    const Velocity velocity = launchVelocity(match_.shot(side), side);
    const float scale = 0.025F;
    for (int i = 1; i <= 8; ++i) {
        const float step = scale * static_cast<float>(i);
        rect(renderer, muzzleX(side, match_.shipX(side)) + ballSize * 0.5F + velocity.x * step - 2.0F,
             muzzleY() + ballSize * 0.5F + velocity.y * step - 2.0F, 4.0F, 4.0F, cream);
    }
}

void PirateCannonsGame::drawHud(SDL_Renderer* renderer) const
{
    rect(renderer, 0.0F, 0.0F, static_cast<float>(width), 30.0F, {30, 45, 70});
    const bool twoPlayers = match_.mode() == Mode::TwoPlayers;
    text(renderer, 16.0F, 11.0F,
         std::string("PIRATE CANNONS - ") + (twoPlayers ? "2 PLAYERS" : match_.difficulty().name), cream);
    char line[96];
    std::snprintf(line, sizeof line, "%s %d - %d %s   FIRST TO %d", twoPlayers ? "P1" : "YOU",
                  match_.points(Side::Left), match_.points(Side::Right), twoPlayers ? "P2" : "CPU", pointsToWin);
    centeredText(renderer, 11.0F, line, cream);

    // Wind: arrows for direction, one per 15 units of strength.
    const float wind = match_.wind();
    const int arrows = std::max(1, static_cast<int>(std::abs(wind) / 15.0F + 0.5F));
    const std::string windArrows(static_cast<std::size_t>(arrows), wind < 0.0F ? '<' : '>');
    std::snprintf(line, sizeof line, "WIND %s %.0f", windArrows.c_str(), std::abs(wind));
    text(renderer, static_cast<float>(width) - 8.0F * static_cast<float>(std::string(line).size()) - 16.0F, 11.0F,
         line, std::abs(wind) > 40.0F ? alert : cream);

    // The aiming side's cannon and chain shots, in the sea below.
    const Side aiming = match_.human(match_.turn()) ? match_.turn() : Side::Left;
    const Shot& shot = match_.shot(aiming);
    std::snprintf(line, sizeof line, "%s: ANGLE %2.0f  POWER %3.0f", name(aiming), shot.angle, shot.power);
    text(renderer, 20.0F, seaY + 46.0F, line, cream);
    const float power = (shot.power - minPower) / (maxPower - minPower);
    rect(renderer, 20.0F, seaY + 60.0F, 160.0F, 6.0F, {20, 40, 70});
    rect(renderer, 20.0F, seaY + 60.0F, 160.0F * power, 6.0F, {250, 200, 90});
    std::snprintf(line, sizeof line, "CHAIN SHOTS %d: LEFT+RIGHT+SPACE", match_.chainShotsLeft(aiming));
    text(renderer, 20.0F, seaY + 76.0F, line, match_.chainShotsLeft(aiming) > 0 ? ready : dim);

    // The sail meter, while a player's ship is under fire.
    if (match_.state() == Match::State::Flying && match_.human(other(match_.turn()))) {
        const float sailShare = match_.sailLeft() / match_.difficulty().sailPerTurn;
        std::snprintf(line, sizeof line, "INCOMING! %s: A/D TO DODGE", name(other(match_.turn())));
        text(renderer, 520.0F, seaY + 46.0F, line, match_.canSteer() ? alert : dim);
        rect(renderer, 520.0F, seaY + 60.0F, 160.0F, 6.0F, {20, 40, 70});
        rect(renderer, 520.0F, seaY + 60.0F, 160.0F * sailShare, 6.0F, crest);
    }
    text(renderer, 20.0F, static_cast<float>(height) - 14.0F,
         "UP/DOWN ANGLE  LEFT/RIGHT POWER  SPACE FIRE  A/D DODGE  P PAUSE  F3 POOL", dim);

    switch (match_.state()) {
    case Match::State::Aiming:
        notice(renderer, 44.0F, twoPlayers ? std::string(name(match_.turn())) + "'S TURN" : std::string("YOUR TURN"),
               {40, 90, 60}, cream);
        break;
    case Match::State::CpuAiming:
        notice(renderer, 44.0F, "THE CPU IS AIMING...", {90, 40, 40}, cream);
        break;
    case Match::State::RoundOver:
        if (match_.sinking(match_.sunk())) {
            const Side scorer = other(match_.sunk());
            notice(renderer, 200.0F,
                   twoPlayers || scorer == Side::Right ? std::string(name(scorer)) + " SCORES!"
                                                       : std::string("YOU SCORE!"),
                   {30, 45, 70}, cream);
            notice(renderer, 232.0F, "NEW ROCKS FOR THE NEXT ROUND...", {30, 45, 70}, cream);
        }
        break;
    case Match::State::MatchOver: {
        const Side winner = match_.points(Side::Left) > match_.points(Side::Right) ? Side::Left : Side::Right;
        notice(renderer, 200.0F,
               twoPlayers || winner == Side::Right ? std::string(name(winner)) + " WINS THE MATCH!"
                                                   : std::string("YOU WIN THE MATCH!"),
               {30, 45, 70}, cream);
        notice(renderer, 232.0F, "PRESS R FOR THE START SCREEN", {30, 45, 70}, cream);
        break;
    }
    case Match::State::Flying:
    case Match::State::Title:
        break;
    }
    if (match_.outcomeSecondsLeft() > 0.0F && match_.state() != Match::State::MatchOver) {
        centeredText(renderer, 80.0F, outcomeText(match_.outcome()),
                     match_.outcome() == Match::Outcome::Hit ? alert : cream);
    }
    if (paused_) {
        shade(renderer, 0.0F, 30.0F, static_cast<float>(width), static_cast<float>(height) - 30.0F, ink, 140);
        notice(renderer, 260.0F, "PAUSED - PRESS P TO RESUME", {30, 45, 70}, cream);
    }
}

void PirateCannonsGame::drawTitle(SDL_Renderer* renderer) const
{
    shade(renderer, 0.0F, 0.0F, static_cast<float>(width), static_cast<float>(height), ink, 160);
    notice(renderer, 50.0F, "PIRATE CANNONS", {30, 45, 70}, cream);
    centeredText(renderer, 90.0F, "TAKE TURNS FIRING OVER THE ROCKS. ONE HIT SINKS A SHIP: FIRST TO 3 WINS", cream);
    centeredText(renderer, 106.0F, "SET THE ANGLE AND POWER, WATCH THE WIND, AND BLAST A WAY THROUGH THE ROCKS", dim);

    for (int i = 0; i <= twoPlayerChoice; ++i) {
        const bool chosen = i == titleChoice_;
        const float y = 146.0F + 44.0F * static_cast<float>(i);
        std::string label;
        std::string blurb;
        if (i == twoPlayerChoice) {
            label = "2 PLAYERS";
            blurb = "TAKE TURNS ON ONE KEYBOARD";
        } else {
            const Difficulty& difficulty = difficultyFor(static_cast<Level>(i));
            label = std::string("1 PLAYER - ") + difficulty.name;
            blurb = difficulty.blurb;
        }
        if (chosen) {
            rect(renderer, 270.0F, y - 8.0F, 420.0F, 38.0F, {40, 90, 60});
        }
        centeredText(renderer, y, chosen ? "> " + label + " <" : label, chosen ? cream : dim);
        centeredText(renderer, y + 14.0F, blurb, chosen ? cream : dim);
    }
    centeredText(renderer, 336.0F, "UP/DOWN TO CHOOSE, SPACE TO SET SAIL", cream);
    centeredText(renderer, 360.0F, "ARROWS AIM, SPACE FIRES, LEFT+RIGHT+SPACE TOGETHER FIRES A CHAIN SHOT", dim);
    centeredText(renderer, 376.0F, "A/D STEERS YOUR SHIP OUT OF THE WAY WHILE A SHOT IS COMING AT YOU", dim);
}
