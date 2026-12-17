#pragma once

// The story so far (the web game's GAME.flags, story.js) and a queue of dialog steps and actions, so a
// sayChain([...]) of the web game becomes a list of steps run one after another.

#include "bn_string.h"
#include "bn_string_view.h"
#include "bn_vector.h"
#include "party.h"

class dialog;

struct game_state
{
    bool dad_waved = false;
    bool dad_intro = false;
    bool rival_picked = false;
    bool nets = false;
    bool z1_start = false;
    bool watch = false;
    int partner = -1;      // species of Fletcher's partner (GAME.party[0]); -1 = none yet
    int rival = -1;        // Delaney's partner
    int tip = 0;
    bool smartwatch = false;

    // GAME.party, GAME.bag, GAME.money, the field guide (GAME.seen / GAME.caught by species)
    bn::vector<critter, 6> party;
    bn::vector<critter, 40> box;   // the CRITTER BOX on Fletcher's computer
    uint16_t bag[mon_data::ITEMS] = {};
    int money = 500;
    uint64_t seen = 0;
    uint64_t caught = 0;
    uint64_t seen_ph = 0;      // GAME.seenPh / caughtPh: by Field Guide entry (every growth phase has its own)
    uint64_t caught_ph = 0;
    int trainer_id = 0;        // GAME.trainerId: 5 digits, for the trainer card
    int zone = 1;              // GAME.flags.zone: the zones open so far
    bool whiteout = false;     // lost a battle: Mom fixes up the team at home
    bool first_wild = false;
    int woods_steps = -1;      // calm steps in the woods since the last critter (-1: never been)
    int badges = 0;            // GAME.flags.badges: one bit for each (trainer_data::BADGES order)
    int day = 1;               // GAME.day
    int clock = 8 * 60;        // GAME.clock: minutes after midnight
    int clock_frames = 0;      // frames into the current minute
    static constexpr int TRAINER_SLOTS = 64;
    // GAME.flags.trainers: the day each route trainer was beaten (-1: not yet); for a boss (GAME.flags.bosses),
    // beaten at all
    int16_t trainer_day[TRAINER_SLOTS];
    uint32_t clues = 0;        // GAME.flags.clues: one bit for each trainer_data::CLUES
    bool biking = false;       // GAME.biking: riding the bike (outdoors only)
    uint8_t birdhouses = 0;    // GAME.flags.birdhouses: one bit for each Fawn Pond Park station checked (1..5)
    // the watch's calls (maybeIncomingCall): when the last one came (in game minutes since day 0), and the
    // curfew calls already made (momDusk: the day; momNight: the night; dadNight)
    int last_call_at = -9999;
    int mom_dusk = -1, mom_night = -1;
    bool dad_night = false;
    uint64_t found = 0;          // GAME.flags.found: one bit for each item_points::POINTS prize picked up
    bool pick_returned = false;  // flags.pickReturned: Dad got his LUCKY PICK back
    int cam_next = 0;          // GAME.flags.camNext: Desmond radios a tip after this (game minutes since day 0)
    int cam_tip = 0;           // GAME.flags.camTip
    int ride_home = -1;        // GAME.flags.rideHome: what the ride cost (Mom brings it up at the door)
    int report = 0;            // GAME.flags.report: the zone whose boss Fletcher is on his way home to tell Dad about
    // Delaney the rival (story.js): GAME.rival.level, and her flags. del_last: 1 Fletcher won the last battle,
    // 2 she did. del3: the park-exit battle, 1 met, 2 won, 3 lost. Times in game minutes since day 0.
    int rival_level = 5;
    bool del_first = false, del_challenge = false, del_waiting = false, del_gloat = false;
    int del_battles = 0, del_wins = 0, del_losses = 0, del_last = 0, del3 = 0;
    int del_after_at = -1, del_next = 0, del_grown = 0;
    // Dad's calls: the welcome (after 6 minutes outside), and when the Field Guide has 3 and 6 wild critters
    bool dad_welcome = false, dad3 = false, dad6 = false;
    int outside_min = 0;
    int first_wild_at = -1;
    // Zone 5's playground (clarkDropOff): Clark dropped the girls off; where Elodie hides (0 swings, 1 slide, 2 tube;
    // picked once per save) and the tile she jumped out onto (-1: still hiding)
    bool clark_drop = false;
    int elodie_spot = -1;
    int elodie_x = -1, elodie_y = -1;
    // Zone 6's soccer field: the balls and cones picked up for Remy (one bit per world_info::GEAR), whether he asked
    // yet (flags.cleanup), and Delaney's battle at the field gate (del4: 1 met, 2 won, 3 lost)
    int cleanup = 0;
    bool cleanup_open = false;
    int del4 = 0;
    // Zone 7's Dark Forest: Old Conrad's trail lanterns lit (a bit each, CABIN.lanterns), and Delaney at the edge
    // of the woods (del5: 1 met, 2 won, 3 lost, 4 he said no)
    int lanterns = 0;
    int del5 = 0;
    // Zone 8's cul-de-sac: the numbers of Mr. Thornton's gate code Fletcher knows (a bit each, sterCode), the gate
    // opened with the keypad (sterGate), and whether he has been by the gate or the sign (sterSeen)
    int thorn_code = 0;
    bool thorn_gate = false;
    bool thorn_seen = false;
    bool golden_net = false;   // flags.goldenNet: Mr. Thornton gave it (it may be used up since)
    // the finale (flags.finale): 1 Delaney called (meet her in the back yard tonight), 2 he won, 3 the end. Then
    // flags.gameDone, and the next morning's lines (flags.morningAfter)
    int finale = 0;
    int finale_tries = 0;
    bool game_done = false;
    bool morning_after = false;
    // after the game (Version 104): the badge bosses' rematches (by EAGLE_BOSSES; the day of the last one won), the
    // ones that told their piece of the Libertalon legend (flags.eagleClues), and the day it got away (flags.eagleGone)
    int eagle_clues = 0;
    int rematch_day[8] = { -1, -1, -1, -1, -1, -1, -1, -1 };
    int eagle_gone = -1;
    int eagle_seen_day = -1;
    bool mom_thanks = false;
    bool mom_treats = false;   // flags.momTreats: Mom's pantry clue (Zone 8)
    bool mom_sister = false;   // flags.momSister: "Have you seen your sister?" (after Delaney's call)
    int del_happy = 0;
    int16_t encore[10] = { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };   // GAME.flags.encore: the day the charm was used, by zone
    // what each neighbor has done (GAME.flags.res[id]: { day, done, n, told }), by resident_data::RESIDENTS index
    static constexpr int RESIDENTS = 144;
    int16_t res_day[RESIDENTS];
    uint8_t res_n[RESIDENTS] = {};
    uint8_t res_told[RESIDENTS] = {};
    uint8_t res_done[RESIDENTS] = {};

    game_state()
    {
        for(int16_t& d : res_day)
        {
            d = -1;
        }

        for(int16_t& d : trainer_day)
        {
            d = -1;
        }
    }
    uint32_t play_frames = 0;  // GAME.playMs, counted in frames
    bool fresh = true;         // a new game that hasn't been saved yet (no "Good morning" twice)
};

extern game_state game;

// What a script action asks main.cpp to do.
enum script_action
{
    ACT_NONE = 0,
    ACT_PICK_PET,          // if the last answer was YES: the pet in `arg` joins (Room.petTalk onYes)
    ACT_RIVAL_PICKS,       // Delaney takes the pet in `arg` (rivalPicks)
    ACT_DELANEY_LEAVES,    // Delaney walks out the front door; the script waits until she is gone
    ACT_FACE_PLAYER,       // the person `arg` turns to Fletcher
    ACT_LET_WANDER,        // the person `arg` goes back to wandering around
    ACT_HEAL,              // healTeam()
    ACT_SHOP,              // the screen goes dark while Dad works in the shop: "Bang! Clank! Whirrr..."
    ACT_SLEEP,             // if the last answer was YES: sleep until morning (sleepUntilMorning)
    ACT_RIDE,              // if the last answer was YES: Mom comes to pick him up (startRide)
    ACT_RIDE_PICKUP,       // Mom comes to get him (ridePickup)
    ACT_RIDE_HOME,         // the car drops him at home (rideHome)
    ACT_FISH,              // if the last answer was YES: cast a line off the pier (Overworld.fish)
    ACT_FISH_BITE,         // a bite: the battle with what bit
    ACT_RAY_SONG,          // if the last answer was YES: listen to Ray's song (rayListen)
};

class script
{

public:
    void clear();

    [[nodiscard]] bool busy() const
    {
        return _next < _steps.size() || _waiting;
    }

    // Queue lines (copied), optionally ending with a YES / NO question.
    void say(std::initializer_list<bn::string_view> lines, bool ask = false);
    void act(int action, int arg = 0);
    // who says the lines queued after this (faces::id, -1 nobody): their tag over the box
    void speaker(int who);
    // the next lines queued show this critter's card (opts.sprite)
    void card(int species, int phase = 0);

    // A step that waits for main.cpp (ACT_DELANEY_LEAVES) is finished.
    void resume()
    {
        _waiting = false;
    }

    // Call when the dialog is closed: shows the next lines, or returns the next action to do (and its arg).
    int run(dialog& talk, int& arg);

private:
    struct step
    {
        int action;     // ACT_NONE: lines
        int arg;
        int first, count;
        bool ask;
        int speaker = -1;
        int card = -1, card_phase = 0;
    };

    bn::vector<step, 32> _steps;   // (the longest scene today, a whiteout plus a report, is about 15)
    int _next = 0;
    bool _waiting = false;
    int _used = 0;
    int _speaker = -1;
    bool _speaker_first = false;   // speaker() started a new script: the say() after it keeps it
    int _card = -1, _card_phase = 0;
};

// The lines (and steps) for talking to someone or something in the house. Each returns true if it queued anything.
void dad_talk(script& s);
void mom_talk(script& s);
void delaney_talk(script& s);
void pet_talk(script& s, int species);
void partner_talk(script& s);
void rival_picks(script& s, int mine);
// ZONE_REPORTS: Fletcher tells Dad about the zone's boss, and the next zone opens
void zone_report(script& s);
// dadTip(): what to do next, or one of Dad's tips
[[nodiscard]] const char* dad_tip();
// wildSeen(): the wild critters in the Field Guide
[[nodiscard]] int wild_seen();
// Delaney trains too (story.js rivalUp, rivalTrain, rivalBattleOver), and calls to brag (kenBrag)
void rival_up(int level);
void rival_train();
void rival_battle_over(bool won, int level);
void del_brag(bn::istring& out);

// Version 104: Libertalon, the mythical eagle. The eight badge bosses (EAGLE_BOSSES) rematch after the game
constexpr int EAGLE_BOSS_COUNT = 8;
extern const char* const EAGLE_BOSSES[EAGLE_BOSS_COUNT];
int eagle_boss(const char* id);   // its EAGLE_BOSSES index, or -1
[[nodiscard]] bool eagle_ready();    // all eight clues (and the game is done)
[[nodiscard]] bool eagle_caught();
[[nodiscard]] bool eagle_here();     // perched by the pier right now (6 AM to noon)
void rival_grow_lines(bn::istring& first, bn::istring& second, bn::istring& third);
[[nodiscard]] int badge_count();

// the clock (story.js): isNight (8 PM to 6 AM), isEvening (from 6 PM), darkness() in thousandths (0 to 550)
[[nodiscard]] bool is_night();
[[nodiscard]] bool is_evening();
[[nodiscard]] int darkness_permille();
void tick_clock();   // once a frame while the game runs freely
void time_label(bn::istring& out);   // "7:05 PM"
// pressing down on home1's mat: true (and lines queued) if someone stops him
bool home_mat_stop(script& s);
const char* species_name(int species);
void new_game();
void mark_seen(int species, int phase = 0);
void mark_caught(int species, int phase = 0);
// The Field Guide (menu.js guideEntries): one entry per growth phase for critters that grow, numbered from 1.
[[nodiscard]] int guide_size();
bool guide_entry(int index, int& species, int& phase);   // false for a number with no critter yet
[[nodiscard]] int guide_index(int species, int phase);
[[nodiscard]] bool guide_seen(int index);
[[nodiscard]] bool guide_caught(int index);
