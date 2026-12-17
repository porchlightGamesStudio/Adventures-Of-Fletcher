#pragma once

// Critters: the web game's mon objects ({ species, level, phase, xp, hp, moves, pp }) and the rules in mons.js
// that build them (makeMon, statsAt, xpForLevel, phaseFor, healMon).

#include <cstdint>

#include "bn_random.h"
#include "mon_data.h"

struct critter
{
    uint8_t species = 0;
    uint8_t level = 1;
    uint8_t phase = 0;
    uint8_t grow_wait = 0;      // held B while growing up at this level: wait for the next one (0 = not waiting)
    int16_t hp = 0;
    int32_t xp = 0;
    uint8_t moves[4] = {};
    uint8_t pp[4] = {};
    uint8_t move_count = 0;
};

struct stats
{
    int hp, atk, def, spd;
};

[[nodiscard]] stats stats_at(int species, int level, int phase);
[[nodiscard]] int max_hp(const critter& m);
[[nodiscard]] int xp_for(int level);
[[nodiscard]] int phase_for(int species, int level);
[[nodiscard]] int art_of(const critter& m);
[[nodiscard]] const char* phase_label(const critter& m);   // "" for critters with one look
[[nodiscard]] critter make_critter(int species, int level);
// full HP and PP; true if it needed it
bool heal_critter(critter& m);
// the mon's name, e.g. "Pepper"
[[nodiscard]] const char* critter_name(const critter& m);

// shared random numbers for the rules (Math.random in the web game)
bn::random& rules_rng();
// 0 <= result < n
[[nodiscard]] int roll(int n);
