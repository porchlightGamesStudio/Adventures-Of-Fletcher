#pragma once

// The input script for USERFLAGS=-DTEST_INPUT builds (see input.h). Pick one with -DTEST_SCRIPT_<NAME>.

#if ! defined(TEST_SCRIPT_ASK) && ! defined(TEST_SCRIPT_BATTLE) && ! defined(TEST_SCRIPT_CATCH) && ! defined(TEST_SCRIPT_TITLE) && ! defined(TEST_SCRIPT_SLOTS) && ! defined(TEST_SCRIPT_MENU) && ! defined(TEST_SCRIPT_MENU_HOME) && ! defined(TEST_SCRIPT_TRAINER)
// The opening: downstairs, Dad's talk, pick Pepper, Delaney leaves, Mom's watch, out the door with Pepper.
#define TEST_SCRIPT \
    "W30 U48 R160 U16 L16 W40 T " \
    "D16 D16 L8 A T " \
    "D16 R16 D16 D2 A T " \
    "U16 U16 U16 L16 L16 L16 L16 L16 L16 L16 L16 L16 L2 A T " \
    "R16 R16 D16 D16 D16 D16 D16 D16 W40 " \
    "D32 L48 R16 U16 W60"
#endif

#if defined(TEST_SCRIPT_ASK)
// Stops on the YES / NO question when picking Pepper.
#undef TEST_SCRIPT
#define TEST_SCRIPT \
    "W30 U48 R160 U16 L16 W40 T " \
    "D16 D16 L8 A T " \
    "D16 R16 D16 D2 A W150 A W150 A W150 A W150 A W150 A W150 W600"
#endif

#if defined(TEST_SCRIPT_BATTLE)
// Starts by the tall grass (START_TX=148 START_TY=289, TEST_ENCOUNTER): one step in, then FIGHT with the first
// move until the battle is over.
#define TEST_SCRIPT     "W30 L16 W60 T W40 "     "A W20 A T W40 A W20 A T W40 A W20 A T W40 A W20 A T W40 A W20 A T W40 "     "A W20 A T W40 A W20 A T W40 A W20 A T W40 A W20 A T W40 A W20 A T W600"
#endif

#if defined(TEST_SCRIPT_CATCH)
// Same start: one step into the grass, then BAG, the Critter Net, until it's caught.
#define TEST_SCRIPT     "W30 L16 W60 T W40 "     "R2 W10 A W20 D2 W10 A T W40 R2 W10 A W20 D2 W10 A T W40 R2 W10 A W20 D2 W10 A T W40 "     "R2 W10 A W20 D2 W10 A T W40 R2 W10 A W20 D2 W10 A T W40 W600"
#endif

#if defined(TEST_SCRIPT_TITLE)
// With TEST_TITLE: the title's first line (NEW GAME on a blank cartridge, CONTINUE after), the wake-up lines,
// downstairs and Dad's talk, pick Pepper, then stand still so it saves.
#define TEST_SCRIPT     "W60 A W40 T "     "W30 U48 R160 U16 L16 W40 T "     "D16 D16 L2 A T W120 D2 W600"
#endif

#if defined(TEST_SCRIPT_SLOTS)
// With TEST_TITLE, run again and again on one .sav: NEW GAME fills the next empty slot (and saves after the
// wake-up lines); once all three are full, NEW GAME shows ALL 3 SLOTS ARE FULL, then DELETE A SAVE? for slot 1.
#define TEST_SCRIPT "W60 D2 W10 A W40 T W200 A W60 W2000"
#endif

#if defined(TEST_SCRIPT_MENU)
// Start outdoors (START_TX=148 START_TY=289): START, TEAM (summary's three pages), BAG (a Potion on a healthy
// critter, the NETS pocket), FIELD GUIDE, the trainer card, then START to close.
#define TEST_SCRIPT \
    "W30 S W40 " \
    "D2 W10 A W60 A W30 A W60 R2 W40 R2 W40 X W30 X W40 " \
    "D2 W10 A W60 A W30 A W40 A W60 T W30 X W40 R2 W10 R2 W40 X W40 " \
    "U2 W10 U2 W10 A W60 A W60 T W30 X W40 " \
    "D2 W10 D2 W10 D2 W10 A W60 X W40 S W600"
#endif

#if defined(TEST_SCRIPT_MENU_HOME)
// Downstairs after Dad's talk: START, TEAM (a full-screen page puts the room away), back, close: everyone
// should be where they were.
#define TEST_SCRIPT "W30 U48 R160 U16 L16 W40 T W30 S W40 D2 W10 A W60 X W30 X W40 S W300"
#endif

#if defined(TEST_SCRIPT_TRAINER)
// Start three tiles north of Paper Boy Reid (START_TX=173 START_TY=285): one step south and he spots Fletcher,
// walks up, battles (FIGHT with the first move), then talking to him again gives his after lines.
#define TEST_SCRIPT     "W20 D16 W120 T W40 "     "A W20 A T W40 A W20 A T W40 A W20 A T W40 A W20 A T W40 A W20 A T W40 A W20 A T W40 "     "A W20 A T W40 A W20 A T W40 A W20 A T W40 A W20 A T W40 A W20 A T W200 A T W300"
#endif

#if defined(TEST_SCRIPT_BOSS)
// Next to a boss (Nina: START_TX=139 START_TY=299 START_FACING=1; Jonas: START_TX=157 START_TY=349
// START_FACING=3 TEST_NINA_BEATEN): talk, battle (FIGHT with the first move), then whatever comes after
// (Jonas: the badge, home, Dad's report), then talk again.
#define TEST_SCRIPT "W5 A W20 T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 "  "T W200 A T W300 A T W600"
#endif

#if defined(TEST_SCRIPT_CLUE)
// Just south of the popsicle stick (START_TX=168 START_TY=344 START_FACING=1): pick it up and walk into its spot,
// then (TEST_HAS_BIKE) hop on the bike, ride right and down, hop off and walk.
#define TEST_SCRIPT "W60 A W20 T W40 U16 W30 E W30 R40 W10 D40 W30 E W20 R32 W600"
#endif

#if defined(TEST_SCRIPT_NIGHT)
// Outdoors after dark (START_CLOCK=1270): look around, then Mom calls; YES to the ride home, and her talk at the door.
#define TEST_SCRIPT "W200 T W60 T W400"
#endif

#if defined(TEST_SCRIPT_HINT)
// Zone 2 with Rhett beaten (START_ZONE=2 TEST_BOSSES_BEATEN=3): walk up toward Desmond as the static gets louder,
// then (START_FACING into him) battle him, the SIGNAL BADGE, home and Dad's report.
#define TEST_SCRIPT "W60 U16 U16 U16 U16 U16 U16 W60 U16 U16 U16 U16 U16 U16 W200"
#endif

#if defined(TEST_SCRIPT_WHISTLE)
// Zone 3 at dusk with Toby beaten (START_ZONE=3 TEST_BOSSES_BEATEN=5 START_CLOCK=1100): a few steps by the woods.
#define TEST_SCRIPT "W30 L16 R16 L16 R16 W30 T W300"
#endif

#if defined(TEST_SCRIPT_IDLE)
// Stands still (to look at the night lights: START_CLOCK=1250, a walk left and back along the street).
#undef TEST_SCRIPT
#define TEST_SCRIPT "W120 L16 L16 L16 L16 L16 L16 L16 L16 W120 R16 R16 R16 R16 R16 R16 R16 R16 W6000"
#endif

#if defined(TEST_SCRIPT_TALK)
// Faces something (START_FACING): A, talk it through, then stand there.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W60 A W20 T W60 A W20 T W600"
#endif

#if defined(TEST_SCRIPT_Z5)
// Zone 5: a step toward the playground gate (Clark's drop-off), then up to Lena and battle her.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W30 U16 W30 T W60 T W60 T W30 " "U16 U16 U16 U16 U16 U16 U16 U16 U16 U16 U16 U16 U16 L16 L16 L16 L16 L16 U16 L16 W10 A W20 T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "T W200 A T W300"
#endif

#if defined(TEST_SCRIPT_HIDE)
// Faces a hiding spot: A, then mash through Elodie's battle and what comes after.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W30 A W20 T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "T W200 A T W300 A T W300 A T W600"
#endif

#if defined(TEST_SCRIPT_FINALE)
// Steps into the back yard, then mashes through Delaney's lines, the battle, the family talk and the credits.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W30 U16 W60 T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "T W200 A T W300 A T W300 A T W300 A T W300 A T W600"
#endif

#if defined(TEST_SCRIPT_EAGLE)
// Walks up toward the pier (the eagle's cry), talks to it and mashes through the battle.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W30 U16 W30 T W40 A W20 T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "T W200 A T W600"
#endif

#if defined(TEST_SCRIPT_WATCH)
// Opens the menu, goes down to WATCH, opens it, moves to Delaney and calls her.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W60 S W30 D2 W10 D2 W10 D2 W20 A W60 D2 W10 D2 W60 A W60 T W600"
#endif

#if defined(TEST_SCRIPT_MAP)
// Opens the menu, goes down to MAP and opens it.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W60 S W30 D2 W10 D2 W10 D2 W10 D2 W20 A W600"
#endif

#if defined(TEST_SCRIPT_OPTIONS)
// Opens the menu, wraps up to OPTIONS, opens it, makes the text fast and turns the partner off.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W60 S W30 U2 W10 U2 W30 A W40 R2 W20 D2 W10 D2 W10 L2 W40 X W30 S W600"
#endif

#if defined(TEST_SCRIPT_PC)
// At the computer in his room: CRITTER STORAGE (sends a critter to the box, brings one back), then the
// CRITTER MART (buys 3 Potions), then logs off.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W60 U2 W20 A W60 A W60 A W60 A W40 A W60 A W40 R2 W30 A W60 A W40 X W40 D2 W30 A W40 D2 W20 D2 W40 A W30 U2 W20 U2 W40 A W60 A W60 A W60 A W60 X W40 D2 W20 D2 W30 A W60 A W200"
#endif

#if defined(TEST_SCRIPT_RESIDENT)
// Facing a neighbor: talks to them over and over, pressing A through everything (YES to every question).
#undef TEST_SCRIPT
#define TEST_SCRIPT "W60 A W50 A W50 A W50 A W50 A W50 A W50 A W50 A W50 A W50 A W50 A W50 A W50 A W50 A W50 A W50 A W50 A W50 A W50 A W50 A W50 A W50 A W50 A W50 A W50 A W200"
#endif

#if defined(TEST_SCRIPT_RIDE)
// At night: opens the WATCH, calls Mom and says YES to a ride (her car comes for him).
#undef TEST_SCRIPT
#define TEST_SCRIPT "W60 S W30 D2 W10 D2 W10 D2 W20 A W60 A W60 T W900"
#endif

#if defined(TEST_SCRIPT_LAP)
// Stands in Iona's lane until she runs up, then mashes through her battle and the lap card.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W240 T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "A W20 A T W40 " "T W200 A T W300 A T W300 A T W600"
#endif

#if defined(TEST_SCRIPT_ENDING)
// With TEST_ENDING: the trainer card, A to the credits (they roll to the end by themselves), THE END, A
#undef TEST_SCRIPT
#define TEST_SCRIPT "W90 A W600 W600 W600 W600 W600 W300 A W600"
#endif

#if defined(TEST_SCRIPT_AUDIT)
// Start outdoors: START, then the MAP, the trainer card (FLETCHER) and OPTIONS, one after another (the font audit).
#undef TEST_SCRIPT
#define TEST_SCRIPT "W30 S W40 D2 W10 D2 W10 D2 W10 D2 W10 A W120 X W40 D2 W10 A W120 X W40 D2 W10 D2 W10 A W120 X W40 S W300"
#endif

#if defined(TEST_SCRIPT_INTRO)
// With TEST_INTRO: through Dad's welcome (A on each page), YES to "Your name is FLETCHER, right?", on into the room.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W60 W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W45 A W600"
#endif

#if defined(TEST_SCRIPT_OPENING)
// With TEST_OPENING: no presses, so the whole opening plays, then PRESS START waits and the opening plays again.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W9000"
#endif

#if defined(TEST_SCRIPT_OPENING_SKIP)
// With TEST_OPENING: START during the night run skips to PRESS START, START again goes on.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W400 S W200 S W600"
#endif

#if defined(TEST_SCRIPT_TOPS)
// With START_ROOM: a few steps around the furniture, to see who goes behind what.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W30 L16 W30 L16 W90 D16 W20 L12 W10 L12 W10 L12 W10 L12 W10 R12 W10 R12 W10 R12 W10 R12 W600"
#endif

#if defined(TEST_SCRIPT_PACE)
// Walk back and forth (for PROFILE_CPU: does dusk or night slow the frame down?).
#undef TEST_SCRIPT
#define TEST_SCRIPT "W30 R64 L64 R64 L64 R64 L64 R64 L64 R64 L64 R64 L64 R64 L64 R64 L64 R64 L64 R64 L64 W600"
#endif

#if defined(TEST_SCRIPT_SWAP)
// Outdoors with three critters (TEST_BOX, TEST_EXTRA): START, TEAM, then SWAP the lead around a few times.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W30 S W40 D2 W10 A W60 " \
    "A W30 D2 W10 A W30 D2 W10 A W60 " \
    "A W30 D2 W10 A W30 R2 W10 A W60 " \
    "A W30 D2 W10 A W30 U2 W10 A W60 " \
    "X W40 X W40 W600"
#endif

#if defined(TEST_SCRIPT_CONTINUE)
// With TEST_TITLE and a .sav: CONTINUE, then stand still (it saves), take a few steps (it saves again).
#undef TEST_SCRIPT
#define TEST_SCRIPT "W60 A W200 L16 W30 R16 W30 W600"
#endif

#if defined(TEST_SCRIPT_POTION)
// By the tall grass (TEST_ENCOUNTER): one step in, BAG, the Potion, on the lead at full HP (no effect: stays).
#undef TEST_SCRIPT
#define TEST_SCRIPT "W30 L16 W60 T W40 R2 W20 A W60 A W60 A W200 B W60 W300"
#endif

#if defined(TEST_SCRIPT_CANDY)
// Outdoors with TEST_CANDY: START, BAG, the candy pocket, USE a Mega Candy on the lead, through its lines.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W30 S W40 D2 W10 D2 W10 A W60 R2 W30 A W30 A W60 A W90 A W90 A W90 A W90 A W90 A W90 A W90 A W90 A W90 W300"
#endif

#if defined(TEST_SCRIPT_CARD)
// Outdoors: START, down to FLETCHER, the trainer card (its goal line), then close.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W30 S W40 D2 W10 D2 W10 D2 W10 D2 W10 D2 W10 A W200 X W40 X W600"
#endif

#if defined(TEST_SCRIPT_SWITCH_TRAINER)
// With TEST_TRAINER and TEST_FULL_TEAM: through the trainer's lines, then SWITCH to the TEAM page and pick another.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W60 A W90 A W90 A W90 A W90 A W90 A W90 A W90 A W90 D2 W20 A W60 A W100 R2 W30 A W300 A W120 A W120 A W120 A W120 D2 W20 A W60 D2 W30 A W300"
#endif

#if defined(TEST_SCRIPT_SWITCH)
// Starts by the tall grass (TEST_ENCOUNTER, TEST_FULL_TEAM): one step in, then SWITCH: the TEAM page over the
// battle, try the one that's out, pick the next one.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W30 L16 W60 T W40 D2 W20 A W60 A W100 R2 W30 A W300 A W120 A W120 A W120 A W120 A W120 A W120 D2 W20 A W60 A W100 D2 W30 A W300"
#endif

#if defined(TEST_SCRIPT_TAP)
// Standing in the field: a tap left and a tap up only turn him; holding right walks.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W60 L2 W60 U2 W60 R40 W300"
#endif

#if defined(TEST_SCRIPT_TEXTFIT)
// Outdoors with TEST_ALL_ITEMS and TEST_FULL_TEAM: BAG, through the pockets and down each list (help bar);
// TEAM cards; a summary; the Field Guide.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W30 S W40 D2 W10 D2 W10 A W60 R2 W30 D2 W20 D2 W20 D2 W20 D2 W20 R2 W30 D2 W20 D2 W20 D2 W20 R2 W30 D2 W20 D2 W20 D2 W20 D2 W20 X W40 U2 W20 A W60 A W30 A W60 D2 W40 D2 W40 D2 W40 D2 W40 D2 W40 W200"
#endif

#if defined(TEST_SCRIPT_PRIZE)
// Standing under a prize pouch: face it, pick it up, then START, the MAP (Lena's map pins with TEST_ALL_ITEMS).
#undef TEST_SCRIPT
#define TEST_SCRIPT "W60 U2 W20 U16 W40 U16 W40 A W90 A W60 S W60 D2 W10 D2 W10 D2 W10 D2 W10 A W300"
#endif

#if defined(TEST_SCRIPT_MAILBOX)
// Under a mailbox with a prize tucked inside: face it and look.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W60 U2 W30 A W200 A W100 A W300"
#endif

#if defined(TEST_SCRIPT_LEDGE)
// Above a park ledge (START_TX=210 START_TY=121): walk down onto it (a hop over), then try to walk back up.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W240 D16 W120 D16 W180 U16 W120 D16 W90 D16 W600"
#endif

#if defined(TEST_SCRIPT_AMP)
// Home (START_ROOM=0 START_TX=7 START_TY=4): face the guitar amp and check it (the playtest candy stash).
#undef TEST_SCRIPT
#define TEST_SCRIPT "W90 U2 W30 A W240 A W120 A W300"
#endif

#if defined(TEST_SCRIPT_CLARK)
// Zone 5: a step toward the playground: Clark's blue SUV drives in, the girls hop out, the talk, he drives off.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W30 U16 W360 T W90 T W90 T W90 T W90 T W90 T W90 T W90 T W90 T W90 T W90 T W90 T W90 T W300"
#endif

#if defined(TEST_SCRIPT_SOLID)
// Walks (or rides) up into a sandbox or a planter box: he should stop in front of it.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W30 U16 U16 U16 U16 U16 W60"
#endif

#if defined(TEST_SCRIPT_NOTES)
// Stands near Ray: music notes float up from his guitar now and then.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W900"
#endif

#if defined(TEST_SCRIPT_SOLIDD)
// Walks (or rides) down into a planter box: he should stop in front of it.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W30 D16 D16 D16 D16 D16 W60"
#endif

#if defined(TEST_SCRIPT_LANTERN)
// Faces a Dark Forest lantern: A, and the lines with the shade around the text box.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W60 A W120 T W120 T W120 T W120 T W120 T W200"
#endif

#if defined(TEST_SCRIPT_CABIN)
// Walks around the cabin yard: down, left, right, up the path to the porch.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W60 D16 D16 W30 L16 L16 W30 R16 R16 R16 R16 W30 L16 L16 U16 U16 U16 W60 D16 D16 D16 W200"
#endif

#if defined(TEST_SCRIPT_KENWOODS)
// Delaney at the edge of the Dark Forest: her lines, YES, battle with the first move, her lines, she runs off.
#undef TEST_SCRIPT
#define TEST_SCRIPT "W60 T W60 " "A W20 A T W40 A W20 A T W40 A W20 A T W40 A W20 A T W40 A W20 A T W40 A W20 A T W40 A W20 A T W40 A W20 A T W40 " "A W20 A T W40 A W20 A T W40 A W20 A T W40 A W20 A T W40 A W20 A T W40 A W20 A T W40 A W20 A T W40 A W20 A T W40 " "W900"
#endif
