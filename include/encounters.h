#pragma once

// Wild critters out in the neighborhood (engine.js Overworld.onArrive, rollEncounter, wildLevel; mons.js
// grassTable, woodsTable) and the edges of the zones that are open so far (zones.js zoneAt, turnBack).

#include "party.h"

class script;

// zones.js zoneAt: the zone number at a map tile (0 = none)
[[nodiscard]] int zone_at(int tx, int ty);

// After a step outdoors: true if a wild critter jumps out (and which, and where the battle is).
// grass: the tile is tall grass.
bool wild_encounter(int tx, int ty, bool grass, critter& foe, int& backdrop);

// battleScene(): the battle backdrop for a fight at a map tile (battle_gfx: lawn, woods, meadow, street)
[[nodiscard]] int backdrop_at(int tx, int ty);

// Stepped into a zone that isn't open yet: Dad's call (turnBackLines).
void turn_back_lines(script& s);

// zones.js zoneGoal(): what to do next in the open zone
[[nodiscard]] const char* zone_goal();

// Fawn Pond Park's birdhouse stations checked so far (zones.js birdhouseCount)
[[nodiscard]] int birdhouse_count();

// fishing off the pier (Overworld.fish): a bite this time? and what bit (rollFish)
[[nodiscard]] bool fish_bite();
[[nodiscard]] critter roll_fish(int tx, int ty);

// the woods' floor (engine.js inWoods)
[[nodiscard]] bool in_woods(int tx, int ty);
[[nodiscard]] bool is_road(int tx, int ty);   // a road tile (isRoad: where Mom's car can drive)

// any forest floor within r tiles (engine.js nearWoods)
[[nodiscard]] bool woods_near(int tx, int ty, int r);
