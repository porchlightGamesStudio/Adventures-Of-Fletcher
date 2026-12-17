#pragma once

// The neighborhood's route trainers out on the map (engine.js spawnTrainers, wanderTick, checkTrainerSight).
// All of them stand at their spot when the overworld starts; the ones near the screen get a sprite, pace around
// within their radius, and spot Fletcher when he comes into their line of sight.

#include "bn_string_view.h"
#include "people.h"

namespace trainers
{
    // What the trainers need from the overworld.
    class ground
    {

    public:
        virtual ~ground() = default;

        // a wall, or somewhere people don't stand (npcKeepOff: a door or the tile under one)
        [[nodiscard]] virtual bool keep_off(int tx, int ty) const = 0;

        // the world's own blocking (a trainer's line of sight stops there)
        [[nodiscard]] virtual bool blocked(int tx, int ty) const = 0;
    };

    // Everyone back at their spot, with no sprites (spawnTrainers).
    void reset();

    // No sprites (a battle or a menu page needs the screen); update() brings them back.
    void hide();

    // Who is out there: give sprites to the trainers near the view (view_x, view_y: the screen's top-left in world
    // pixels) and, unless paused, let them pace around. Fletcher stands at (ptx, pty) and steps to (to_x, to_y);
    // his partner is at (fx, fy).
    void update(const ground& g, int view_x, int view_y, bool paused, int ptx, int pty, int to_x, int to_y,
                int fx, int fy);

    // left, top: the screen pixel of the world's origin
    void draw(int left, int top);

    // The trainer standing on (or stepping to) the tile, or -1.
    [[nodiscard]] int at(int tx, int ty);

    // A trainer who hasn't been beaten today with Fletcher in a clear line in front of them (at most SIGHT tiles),
    // or -1. distance: how many tiles away.
    [[nodiscard]] int sees(const ground& g, int ptx, int pty, int& distance);

    // A trainer that turned or took a step since the last call (npcSettled), or -1.
    [[nodiscard]] int settled();

    // The sprite of a trainer near the screen (for the walk over when they spot him), or nullptr.
    [[nodiscard]] person* walker(int index);

    // Where a trainer is.
    void where(int index, int& tx, int& ty, int& facing);

    // Iona stopped running because Fletcher stepped into her lane (lapTick): her index once, else -1
    [[nodiscard]] int lap_stopped();

    // Puts a trainer on a tile (Elodie jumping out of her hiding spot).
    void place(int index, int tx, int ty, int facing);

    // A boss's later look and lines (Jonas's bike gets fixed; Lena once Elodie is found)
    [[nodiscard]] bool later(int index);

    // Turns to face dir (talked to).
    void face(int index, int dir);

    // bossBeaten(id)
    [[nodiscard]] bool boss_beaten(bn::string_view id);

    // a boss's index in trainer_data::TRAINERS, or -1 (not in the port yet)
    [[nodiscard]] int boss_index(bn::string_view id);

    // bossReady: the boss they need beaten first is
    [[nodiscard]] bool boss_ready(int index);
}
