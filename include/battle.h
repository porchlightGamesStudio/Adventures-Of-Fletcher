#pragma once

// A battle: the web game's battle.js (startBattle and everything it calls), from the first line to the wrap-up
// (catching, Exp. Points, level-ups, new moves, growing up). It runs by itself until the battle is over:
// call it between frames, with the overworld already put away.

#include "party.h"

class dialog;

enum battle_result
{
    RESULT_WIN,
    RESULT_LOSE,
    RESULT_RUN,
    RESULT_CAUGHT,
};

struct battle_setup
{
    int backdrop = 0;     // battle_gfx: 0 lawn, 1 woods, 2 meadow, 3 street
    critter foe;          // a wild critter, or a trainer's first
    int trainer = -1;     // trainer_data::TRAINERS index for a trainer battle
    critter team[6];      // a trainer's critters (team[0] is foe)
    int team_count = 0;
    bool rematch = false; // a boss rematch: smarter, and double the prize (startBossBattle)
};

int run_battle(dialog& talk, const battle_setup& setup);

// battle.js candyFeed: party[slot] eats a Level Candy (1 level) or Mega Candy (5), through the level-up lines, new
// moves and growing up, on the grow stage. The candy is already taken from the bag.
void run_candy(dialog& talk, int slot, int levels, const char* candy_name);
