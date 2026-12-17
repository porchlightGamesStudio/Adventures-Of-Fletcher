#pragma once

// The start menu (the web game's menu.js): the main list over the world, and the FIELD GUIDE, TEAM (and each
// critter's summary), BAG and trainer card pages. It runs by itself until it closes.
//
// The world keeps every background palette, so the full-screen pages need it put away: the menu asks main.cpp
// to do that (put_away) and to bring it back (bring_back) when going back to the main list.

#include "bn_string.h"

class dialog;

class menu_host
{

public:
    virtual ~menu_host() = default;

    virtual void put_away() = 0;
    virtual void bring_back() = 0;
    virtual void save_now() = 0;
    [[nodiscard]] virtual bool indoors() const = 0;
    // the zone number where Fletcher stands (zones.js zoneAt; 0 indoors or between zones)
    [[nodiscard]] virtual int zone_here() const = 0;
    // whereAmI: Fletcher's tile (a room's door outside) and a label for it; and home's door
    virtual void where(int& x, int& y, bn::istring& label) const = 0;
    virtual void home(int& x, int& y) const = 0;
};

// returns who Fletcher called from the WATCH page (0 Mom, 1 Dad, 2 Delaney), MENU_BIKE or MENU_WALKIE (USE in
// the bag: the menu closes, then the bike or Desmond on the walkie), or -1
constexpr int MENU_BIKE = 10;
constexpr int MENU_WALKIE = 11;
[[nodiscard]] int run_menu(dialog& talk, menu_host& host);

// In a battle: the TEAM page over it to pick a critter (Switch, the next one after a faint, an item's target).
// out: the one fighting now; forced: B can't back out; for_item: any critter will do (no checks). -1: backed out.
// item: PICK_SWITCH, PICK_KEEP (picking the one that's out keeps it, B keeps it too), or the healing item to use
constexpr int PICK_SWITCH = -1;
constexpr int PICK_KEEP = -2;
[[nodiscard]] int run_team_pick(dialog& talk, const char* hint, int out, bool forced, int item);

// Fletcher's computer (menu.js openPC): CRITTER STORAGE (the CRITTER BOX) and the CRITTER MART
void run_pc(dialog& talk, menu_host& host);

// The end (zones.js openEnding): the trainer card with all 8 badges, the credits rolling up over the critter parade,
// and THE END. titles, names: the route trainers (THE NEIGHBORS).
void run_ending(dialog& talk, menu_host& host, const char* const* titles, const char* const* names, int count);
