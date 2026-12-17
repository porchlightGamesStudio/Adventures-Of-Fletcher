#pragma once

// The boot-up opening before the title (opening.cpp): a studio card, a short critter cinematic and PRESS START.

// The opening once (A or START skips it). Ends on a white or black screen.
void run_opening();

// PRESS START over the title. True once it's pressed; false after a long wait with no press.
bool run_press_start();

// The opening and PRESS START, again and again until START is pressed.
void run_boot();
