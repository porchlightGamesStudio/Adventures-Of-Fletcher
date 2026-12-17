#pragma once

// The title screen and its save slots (the web game's #title and its t-menu, Version 108):
// CONTINUE (the slot last played), NEW GAME (the first empty slot; with all three full, pick one to delete
// first), LOAD GAME. D-pad moves, A chooses, B goes back.

#include "save.h"

// Runs until a game is chosen. `game` is then that save (or a new game); returns true for a new game.
bool run_title(save::place& where);
