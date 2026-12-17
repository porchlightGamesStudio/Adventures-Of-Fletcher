#include "save.h"

#include "bn_sram.h"
#include "bn_common.h"
#include <new>

#include "story.h"
#include "party.h"
#include "trainer_data.h"
#include "resident_data.h"
#include "world_info.h"
#include "item_points.h"

namespace save
{
namespace
{
    constexpr uint32_t MAGIC = 0x48434C46;   // "FLCH"
    // 2: the Field Guide by growth phase (seen_ph, caught_ph); 3: the clock, trainers; 4: bosses, clues, the report;
    // 5: the birdhouses; 6: Delaney the rival, Dad's calls; 7: the Encore Charm's days; 8: the playground; 9: the soccer field;
    // 10: the Dark Forest; 11: the cul-de-sac; 12: the finale; 13: the postgame; 14: residents;
    // 15: two copies of each slot (a sequence number), the calls' timers
    constexpr int VERSION = 17;
    constexpr int V3_TRAINERS = 40;
    constexpr int HEADER_VERSION = 1;   // the header's own layout (not the slots': older slots still load)
    constexpr int SLOT_BASE = 0x400;
    constexpr int SLOT_SIZE = 0x1000;
    // Each slot has two copies: bank A where saves always were, bank B after the three. A save goes to the copy
    // that isn't the newest, so a power cut in the middle of one leaves the other whole.
    constexpr int BANK_B = SLOT_BASE + 3 * SLOT_SIZE;
    static_assert(BANK_B + 3 * SLOT_SIZE <= 32 * 1024);

    constexpr int bank_offset(int slot, int bank)
    {
        return (bank ? BANK_B : SLOT_BASE) + slot * SLOT_SIZE;
    }

    struct header
    {
        uint32_t magic;
        int32_t version;
        int32_t slot;
        uint32_t opt_magic;   // the options (OPT_MAGIC once written: an older header doesn't have them)
        uint8_t opt_text, opt_run, opt_follow, opt_sound;
    };

    constexpr uint32_t OPT_MAGIC = 0x4f505431;   // "OPT1"
    static_assert(sizeof(header) <= SLOT_BASE);
    options current_options;

    struct file
    {
        uint32_t magic;
        int32_t version;
        uint32_t checksum;

        int16_t room, x, y, facing;

        uint8_t dad_waved, dad_intro, rival_picked, nets, z1_start, watch, smartwatch, whiteout, first_wild;
        int8_t partner, rival;
        int16_t tip, zone, woods_steps, badges, day;
        int32_t money;
        uint32_t play_frames;
        uint64_t seen, caught;
        uint16_t bag[mon_data::ITEMS];
        uint8_t party_count, box_count;
        critter party[6];
        critter box[40];
        uint64_t seen_ph, caught_ph;   // version 2
        int32_t trainer_id;
        int16_t clock;                 // version 3
        int16_t trainer_day[game_state::TRAINER_SLOTS];   // 40 of them in version 3
        uint32_t clues;                // version 4
        int8_t report;
        uint8_t biking;
        uint8_t birdhouses;            // version 5
        uint8_t del_first, del_challenge, del_waiting, del_gloat;   // version 6
        uint8_t dad_welcome, dad3, dad6, outside_min;
        int16_t rival_level, del_battles, del_wins, del_losses, del_last, del3, del_grown;
        int32_t del_after_at, del_next, first_wild_at;
        int16_t encore[10];            // version 7
        uint8_t clark_drop;            // version 8
        int8_t elodie_spot;
        int16_t elodie_x, elodie_y;
        uint16_t cleanup;              // version 9
        uint8_t cleanup_open;
        int8_t del4;
        uint8_t lanterns;              // version 10
        int8_t del5;
        uint8_t thorn_code;             // version 11
        uint8_t thorn_gate, thorn_seen, golden_net;
        int8_t finale;                 // version 12
        uint8_t finale_tries, game_done, morning_after;
        uint8_t eagle_clues;           // version 13
        uint8_t mom_thanks, del_happy;
        int16_t rematch_day[8];
        int16_t eagle_gone, eagle_seen_day;
        int16_t door_x, door_y;                    // version 14
        int16_t res_day[game_state::RESIDENTS];
        uint8_t res_n[game_state::RESIDENTS], res_told[game_state::RESIDENTS], res_done[game_state::RESIDENTS];
        uint32_t sequence;                         // version 15: which copy is newer
        int32_t last_call_at, cam_next, cam_tip;
        int16_t mom_dusk, mom_night, ride_home;
        uint8_t dad_night;
        uint8_t pick_returned;                     // version 16: the prizes picked up (by item_points::POINTS)
        uint32_t found_lo, found_hi;
        uint8_t mom_treats, mom_sister;            // version 17
    };

    // an older version's file ended where the next version's fields start, plus the struct's padding up to its
    // alignment (the checksum covered that too)
    constexpr int old_size(int end)
    {
        return (end + int(alignof(file)) - 1) & ~(int(alignof(file)) - 1);
    }

    constexpr int V1_SIZE = old_size(int(__builtin_offsetof(file, seen_ph)));
    constexpr int V2_SIZE = old_size(int(__builtin_offsetof(file, clock)));
    constexpr int V3_SIZE = old_size(int(__builtin_offsetof(file, trainer_day)) + V3_TRAINERS * 2);
    constexpr int V4_SIZE = old_size(int(__builtin_offsetof(file, birdhouses)));
    constexpr int V5_SIZE = old_size(int(__builtin_offsetof(file, del_first)));
    constexpr int V6_SIZE = old_size(int(__builtin_offsetof(file, encore)));
    constexpr int V7_SIZE = old_size(int(__builtin_offsetof(file, clark_drop)));
    constexpr int V8_SIZE = old_size(int(__builtin_offsetof(file, cleanup)));
    constexpr int V9_SIZE = old_size(int(__builtin_offsetof(file, lanterns)));
    constexpr int V10_SIZE = old_size(int(__builtin_offsetof(file, thorn_code)));
    constexpr int V11_SIZE = old_size(int(__builtin_offsetof(file, finale)));
    constexpr int V12_SIZE = old_size(int(__builtin_offsetof(file, eagle_clues)));
    constexpr int V13_SIZE = old_size(int(__builtin_offsetof(file, door_x)));
    constexpr int V14_SIZE = old_size(int(__builtin_offsetof(file, sequence)));
    constexpr int V15_SIZE = old_size(int(__builtin_offsetof(file, pick_returned)));
    constexpr int V16_SIZE = old_size(int(__builtin_offsetof(file, mom_treats)));

    static_assert(sizeof(file) <= SLOT_SIZE);
    // the save indexes these tables by position: a re-export that outgrows them needs a VERSION bump and a remap
    static_assert(trainer_data::COUNT <= game_state::TRAINER_SLOTS);
    static_assert(resident_data::COUNT <= game_state::RESIDENTS);
    static_assert(mon_data::MONS <= 64);   // seen / caught bits
    static_assert(trainer_data::CLUE_COUNT <= 32);
    static_assert(world_info::GEAR_COUNT <= 16);
    static_assert(item_points::COUNT <= 64);   // found bits   // cleanup is saved as 16 bits

    header head;
    BN_DATA_EWRAM_BSS file buffer;   // ~2.2 KB: kept out of IWRAM, where the stack lives
    BN_DATA_EWRAM_BSS file other;    // the second copy, while choosing between them

    // what's known about each slot's copies: the newest valid one (-1 none, -2 not looked yet), its sequence,
    // and the checksum of what was last written (to skip writing the same save again)
    int8_t newest[3] = { -2, -2, -2 };
    uint32_t newest_seq[3] = {};
    uint32_t last_sum[3] = {};

    uint32_t sum(const file& f, int size = int(sizeof(file)))
    {
        const auto* bytes = reinterpret_cast<const uint8_t*>(&f);
        uint32_t h = 2166136261u;

        for(int i = 12; i < size; ++i)   // everything after the checksum
        {
            h = (h ^ bytes[i]) * 16777619u;
        }

        return h;
    }

    // versions 6 to 8 kept the day Fletcher last beat Delaney in a trainer slot (41, then 43): the bosses after Miss
    // Greta use those slots now, and nothing keeps Delaney's there any more
    void delaney_moved(file& f, int slot)
    {
        f.trainer_day[slot] = -1;

        if(slot == 41)
        {
            f.trainer_day[42] = -1;
        }
    }

    // what version 17 added, for an older save
    void v17_fields(file& f)
    {
        f.mom_treats = f.mom_sister = 0;
    }

    // what version 16 added, for an older save
    void v16_fields(file& f)
    {
        v17_fields(f);
        f.pick_returned = 0;
        f.found_lo = f.found_hi = 0;
    }

    // what version 15 added, for an older save
    void v15_fields(file& f)
    {
        v16_fields(f);
        f.sequence = 0;
        f.last_call_at = -9999;
        f.cam_next = f.cam_tip = 0;
        f.mom_dusk = f.mom_night = -1;
        f.ride_home = -1;
        f.dad_night = 0;
    }

    // what version 14 added, for an older save
    void v14_fields(file& f)
    {
        v15_fields(f);
        f.door_x = f.door_y = -1;

        for(int i = 0; i < game_state::RESIDENTS; ++i)
        {
            f.res_day[i] = -1;
            f.res_n[i] = f.res_told[i] = f.res_done[i] = 0;
        }
    }

    // what version 13 added, for an older save
    void v13_fields(file& f)
    {
        v14_fields(f);
        f.eagle_clues = 0;
        f.mom_thanks = 0;
        f.del_happy = 0;

        for(int16_t& d : f.rematch_day)
        {
            d = -1;
        }

        f.eagle_gone = -1;
        f.eagle_seen_day = -1;
    }

    // what version 12 added, for an older save
    void v12_fields(file& f)
    {
        v13_fields(f);
        f.finale = 0;
        f.finale_tries = 0;
        f.game_done = 0;
        f.morning_after = 0;
    }

    // what version 11 added, for an older save
    void v11_fields(file& f)
    {
        v12_fields(f);
        f.thorn_code = 0;
        f.thorn_gate = 0;
        f.thorn_seen = 0;
        f.golden_net = 0;
    }

    // what version 10 added, for an older save
    void v10_fields(file& f)
    {
        v11_fields(f);
        f.lanterns = 0;
        f.del5 = 0;
    }

    // what version 9 added, for an older save
    void v9_fields(file& f)
    {
        v10_fields(f);
        f.cleanup = 0;
        f.cleanup_open = 0;
        f.del4 = 0;
    }

    // what version 8 added, for an older save
    void v8_fields(file& f)
    {
        v9_fields(f);
        f.clark_drop = 0;
        f.elodie_spot = -1;
        f.elodie_x = f.elodie_y = -1;
    }

    // what version 7 added, for an older save
    void v7_fields(file& f)
    {
        v8_fields(f);

        for(int16_t& d : f.encore)
        {
            d = -1;
        }
    }

    // what version 6 added, for an older save: Delaney as she was (a save with a battle before is fine: she's
    // waiting out front again only when she calls)
    void v6_fields(file& f)
    {
        f.del_first = f.del_challenge = f.del_waiting = f.del_gloat = 0;
        f.dad_welcome = f.dad3 = f.dad6 = 0;
        f.outside_min = 0;
        f.rival_level = 5;
        f.del_battles = f.del_wins = f.del_losses = f.del_last = f.del3 = f.del_grown = 0;
        f.del_after_at = -1;
        f.del_next = 0;
        f.first_wild_at = -1;
        v7_fields(f);
    }

    // what version 4 added, for an older save
    void v4_fields(file& f, int from)
    {
        for(int i = from; i < game_state::TRAINER_SLOTS; ++i)
        {
            f.trainer_day[i] = -1;
        }

        f.clues = 0;
        f.report = 0;
        f.biking = 0;
        f.birdhouses = 0;
        v6_fields(f);
    }

    // what version 3 added: gameFromSave's defaults
    void new_fields(file& f)
    {
        f.clock = 9 * 60;
        v4_fields(f, 0);
    }

    bool read_bank(int slot, int bank, file& f)
    {
        bn::sram::read_offset(f, bank_offset(slot, bank));

        if(f.magic == MAGIC && f.version == 1 && f.checksum == sum(f, V1_SIZE))
        {
            // from before the Field Guide kept each phase: engine.js gameFromSave fills them in
            f.seen_ph = f.caught_ph = 0;
            f.trainer_id = 10000 + roll(90000);
            new_fields(f);
            return true;
        }

        if(f.magic == MAGIC && f.version == 2 && f.checksum == sum(f, V2_SIZE))
        {
            new_fields(f);
            return true;
        }

        if(f.magic == MAGIC && f.version == 3 && f.checksum == sum(f, V3_SIZE))
        {
            v4_fields(f, V3_TRAINERS);
            return true;
        }

        if(f.magic == MAGIC && f.version == 4 && f.checksum == sum(f, V4_SIZE))
        {
            f.birdhouses = 0;
            v6_fields(f);
            return true;
        }

        if(f.magic == MAGIC && f.version == 5 && f.checksum == sum(f, V5_SIZE))
        {
            v6_fields(f);
            return true;
        }

        if(f.magic == MAGIC && f.version == 6 && f.checksum == sum(f, V6_SIZE))
        {
            delaney_moved(f, 41);
            v7_fields(f);
            return true;
        }

        if(f.magic == MAGIC && f.version == 7 && f.checksum == sum(f, V7_SIZE))
        {
            delaney_moved(f, 41);
            v8_fields(f);
            return true;
        }

        if(f.magic == MAGIC && f.version == 8 && f.checksum == sum(f, V8_SIZE))
        {
            delaney_moved(f, 43);
            v9_fields(f);
            return true;
        }

        if(f.magic == MAGIC && f.version == 9 && f.checksum == sum(f, V9_SIZE))
        {
            v10_fields(f);
            return true;
        }

        if(f.magic == MAGIC && f.version == 10 && f.checksum == sum(f, V10_SIZE))
        {
            v11_fields(f);
            return true;
        }

        if(f.magic == MAGIC && f.version == 11 && f.checksum == sum(f, V11_SIZE))
        {
            v12_fields(f);
            return true;
        }

        if(f.magic == MAGIC && f.version == 12 && f.checksum == sum(f, V12_SIZE))
        {
            v13_fields(f);
            return true;
        }

        if(f.magic == MAGIC && f.version == 13 && f.checksum == sum(f, V13_SIZE))
        {
            v14_fields(f);
            return true;
        }

        if(f.magic == MAGIC && f.version == 14 && f.checksum == sum(f, V14_SIZE))
        {
            v15_fields(f);
            return true;
        }

        if(f.magic == MAGIC && f.version == 15 && f.checksum == sum(f, V15_SIZE))
        {
            v16_fields(f);
            return true;
        }

        if(f.magic == MAGIC && f.version == 16 && f.checksum == sum(f, V16_SIZE))
        {
            v17_fields(f);
            return true;
        }

        return f.magic == MAGIC && f.version == VERSION && f.checksum == sum(f);
    }

    // which of the slot's copies is newest (without keeping either)
    void scan(int slot)
    {
        bool a = read_bank(slot, 0, other);
        uint32_t seq_a = other.sequence;
        bool b = read_bank(slot, 1, other);
        bool use_b = b && (! a || other.sequence > seq_a);
        newest[slot] = int8_t(use_b ? 1 : a ? 0 : -1);
        newest_seq[slot] = use_b ? other.sequence : a ? seq_a : 0;
    }

    // the newer of the slot's two whole copies, into f (not `other`)
    bool read_file(int slot, file& f)
    {
        bool a = read_bank(slot, 0, f);
        bool b = read_bank(slot, 1, other);

        if(b && (! a || other.sequence > f.sequence))
        {
            __builtin_memcpy(static_cast<void*>(&f), static_cast<const void*>(&other), sizeof(file));
            newest[slot] = 1;
        }
        else
        {
            newest[slot] = a ? 0 : -1;
        }

        newest_seq[slot] = (a || b) ? f.sequence : 0;
        return a || b;
    }
}

options& opts()
{
    return current_options;
}

void write_options()
{
    head.opt_magic = OPT_MAGIC;
    head.opt_text = uint8_t(current_options.text);
    head.opt_run = uint8_t(current_options.run);
    head.opt_follow = uint8_t(current_options.follow);
    head.opt_sound = uint8_t(current_options.sound);
    bn::sram::write(head);
}

void init()
{
    bn::sram::read(head);

    if(head.magic == MAGIC && head.opt_magic == OPT_MAGIC)
    {
        current_options.text = bn::min(int(head.opt_text), 3);
        current_options.run = bn::min(int(head.opt_run), 1);
        current_options.follow = bn::min(int(head.opt_follow), 1);
        current_options.sound = bn::min(int(head.opt_sound), 2);
    }

    // (a header from before HEADER_VERSION has the slots' version number in it: any is fine)
    // A bad header is rebuilt on its own: every slot has its own magic and checksum, so they're kept (on a blank
    // cartridge they're already invalid).
    if(head.magic != MAGIC || head.slot < 0 || head.slot >= SLOTS)
    {
        bool had_options = head.magic == MAGIC && head.opt_magic == OPT_MAGIC;
        head.magic = MAGIC;
        head.version = HEADER_VERSION;
        head.slot = 0;

        if(! had_options)
        {
            head.opt_magic = 0;
        }

        write_options();
    }
}

int current()
{
    return head.slot;
}

void use(int slot)
{
    head.slot = slot;
    bn::sram::write(head);
}

summary peek(int slot)
{
    file& f = buffer;
    summary s;

    if(read_file(slot, f))
    {
        s.used = true;

        if(f.party_count)
        {
            s.lead_species = f.party[0].species;
            s.lead_art = art_of(f.party[0]);
        }

        s.badges = __builtin_popcount(uint16_t(f.badges));
        s.day = f.day;
        s.play_frames = f.play_frames;

        for(int i = 0; i < mon_data::MONS; ++i)
        {
            s.caught += int((f.caught >> i) & 1);
        }
    }

    return s;
}

bool load(int slot, place& where)
{
    file& f = buffer;

    if(! read_file(slot, f))
    {
        return false;
    }

    game.~game_state();
    new(&game) game_state();   // in place: a temporary game_state would be another 1.2 KB of stack
    game.fresh = false;
    where.room = f.room;
    where.x = f.x;
    where.y = f.y;
    where.facing = f.facing;
    where.door_x = f.door_x;
    where.door_y = f.door_y;
    game.dad_waved = f.dad_waved;
    game.dad_intro = f.dad_intro;
    game.rival_picked = f.rival_picked;
    game.nets = f.nets;
    game.z1_start = f.z1_start;
    game.watch = f.watch;
    game.smartwatch = f.smartwatch;
    game.whiteout = f.whiteout;
    game.first_wild = f.first_wild;
    game.partner = f.partner;
    game.rival = f.rival;
    game.tip = f.tip;
    game.zone = f.zone;
    game.woods_steps = f.woods_steps;
    game.badges = f.badges;
    game.day = f.day;
    game.money = f.money;
    game.play_frames = f.play_frames;
    game.seen = f.seen;
    game.caught = f.caught;

    for(int i = 0; i < mon_data::ITEMS; ++i)
    {
        game.bag[i] = f.bag[i];
    }

    for(int i = 0; i < f.party_count && i < 6; ++i)
    {
        game.party.push_back(f.party[i]);
    }

    for(int i = 0; i < f.box_count && i < 40; ++i)
    {
        game.box.push_back(f.box[i]);
    }

    game.seen_ph = f.seen_ph;
    game.caught_ph = f.caught_ph;
    game.trainer_id = f.trainer_id;
    game.clock = f.clock;

    for(int i = 0; i < game_state::TRAINER_SLOTS; ++i)
    {
        game.trainer_day[i] = f.trainer_day[i];
    }

    game.clues = f.clues;
    game.report = f.report;
    game.biking = f.biking && where.room < 0;
    game.birdhouses = f.birdhouses;
    game.del_first = f.del_first;
    game.del_challenge = f.del_challenge;
    game.del_waiting = f.del_waiting;
    game.del_gloat = f.del_gloat;
    game.dad_welcome = f.dad_welcome;
    game.dad3 = f.dad3;
    game.dad6 = f.dad6;
    game.outside_min = f.outside_min;
    game.rival_level = f.rival_level;
    game.del_battles = f.del_battles;
    game.del_wins = f.del_wins;
    game.del_losses = f.del_losses;
    game.del_last = f.del_last;
    game.del3 = f.del3;
    game.del_grown = f.del_grown;
    game.del_after_at = f.del_after_at;
    game.del_next = f.del_next;
    game.first_wild_at = f.first_wild_at;

    for(int i = 0; i < 10; ++i)
    {
        game.encore[i] = f.encore[i];
    }

    game.clark_drop = f.clark_drop;
    game.elodie_spot = f.elodie_spot;
    game.elodie_x = f.elodie_x;
    game.elodie_y = f.elodie_y;
    game.cleanup = f.cleanup;
    game.cleanup_open = f.cleanup_open;
    game.del4 = f.del4;
    game.lanterns = f.lanterns;
    game.del5 = f.del5;
    game.thorn_code = f.thorn_code;
    game.thorn_gate = f.thorn_gate;
    game.thorn_seen = f.thorn_seen;
    game.golden_net = f.golden_net;
    game.finale = f.finale;
    game.finale_tries = f.finale_tries;
    game.game_done = f.game_done;
    game.morning_after = f.morning_after;
    game.eagle_clues = f.eagle_clues;
    game.mom_thanks = f.mom_thanks;
    game.del_happy = f.del_happy;

    for(int i = 0; i < 8; ++i)
    {
        game.rematch_day[i] = f.rematch_day[i];
    }

    game.eagle_gone = f.eagle_gone;
    game.eagle_seen_day = f.eagle_seen_day;

    for(int i = 0; i < game_state::RESIDENTS; ++i)
    {
        game.res_day[i] = f.res_day[i];
        game.res_n[i] = f.res_n[i];
        game.res_told[i] = f.res_told[i];
        game.res_done[i] = f.res_done[i];
    }

    game.last_call_at = f.last_call_at;
    game.cam_next = f.cam_next;
    game.cam_tip = f.cam_tip;
    game.mom_dusk = f.mom_dusk;
    game.mom_night = f.mom_night;
    game.ride_home = f.ride_home;
    game.dad_night = f.dad_night;
    game.pick_returned = f.pick_returned;
    game.mom_treats = f.mom_treats;
    game.mom_sister = f.mom_sister;
    game.found = f.found_lo | (uint64_t(f.found_hi) << 32);

    if(f.version < 15 && game.bag[mon_data::IT_WALKIE])
    {
        // an older save didn't keep Desmond's timer: not straight away after Continue
        game.cam_next = game.day * 1440 + game.clock + 90;
    }

    // Delaney's meeting after Greta, Remy or Conrad is only in memory: a save from in the middle of it (before this
    // version, or a power cut) has her met but gone, and no report for Dad. Skip the battle and send him home.
    if(game.report == 0)
    {
        if(game.del3 == 1)
        {
            game.del3 = 4;
            game.report = 4;
        }
        else if(game.del4 == 1)
        {
            game.del4 = 4;
            game.report = 6;
        }
        else if(game.del5 == 1)
        {
            game.del5 = 4;
            game.report = 7;
        }
    }

    if(f.version == 1)
    {
        for(const critter& m : game.party)
        {
            mark_caught(m.species, m.phase);
        }

        for(const critter& m : game.box)
        {
            mark_caught(m.species, m.phase);
        }

        for(int sp = 0; sp < mon_data::MONS; ++sp)
        {
            if((game.seen >> sp) & 1 && ! (game.seen_ph & (uint64_t(1) << guide_index(sp, 0))))
            {
                mark_seen(sp, 0);
            }
        }
    }

    return true;
}

void write(const place& where)
{
    file& f = buffer;
    __builtin_memset(static_cast<void*>(&f), 0, sizeof(f));   // not f = file(): that's a 1.2 KB temporary on the stack
    f.magic = MAGIC;
    f.version = VERSION;
    f.room = int16_t(where.room);
    f.x = int16_t(where.x);
    f.y = int16_t(where.y);
    f.facing = int16_t(where.facing);
    f.door_x = int16_t(where.door_x);
    f.door_y = int16_t(where.door_y);
    f.dad_waved = game.dad_waved;
    f.dad_intro = game.dad_intro;
    f.rival_picked = game.rival_picked;
    f.nets = game.nets;
    f.z1_start = game.z1_start;
    f.watch = game.watch;
    f.smartwatch = game.smartwatch;
    f.whiteout = game.whiteout;
    f.first_wild = game.first_wild;
    f.partner = int8_t(game.partner);
    f.rival = int8_t(game.rival);
    f.tip = int16_t(game.tip);
    f.zone = int16_t(game.zone);
    f.woods_steps = int16_t(game.woods_steps);
    f.badges = int16_t(game.badges);
    f.day = int16_t(game.day);
    f.money = game.money;
    f.play_frames = game.play_frames;
    f.seen = game.seen;
    f.caught = game.caught;
    f.seen_ph = game.seen_ph;
    f.caught_ph = game.caught_ph;
    f.trainer_id = game.trainer_id;
    f.clock = int16_t(game.clock);

    for(int i = 0; i < game_state::TRAINER_SLOTS; ++i)
    {
        f.trainer_day[i] = game.trainer_day[i];
    }

    f.clues = game.clues;
    f.report = int8_t(game.report);
    f.biking = game.biking;
    f.birdhouses = game.birdhouses;
    f.del_first = game.del_first;
    f.del_challenge = game.del_challenge;
    f.del_waiting = game.del_waiting;
    f.del_gloat = game.del_gloat;
    f.dad_welcome = game.dad_welcome;
    f.dad3 = game.dad3;
    f.dad6 = game.dad6;
    f.outside_min = uint8_t(bn::min(game.outside_min, 255));
    f.rival_level = int16_t(game.rival_level);
    f.del_battles = int16_t(game.del_battles);
    f.del_wins = int16_t(game.del_wins);
    f.del_losses = int16_t(game.del_losses);
    f.del_last = int16_t(game.del_last);
    f.del3 = int16_t(game.del3);
    f.del_grown = int16_t(game.del_grown);
    f.del_after_at = game.del_after_at;
    f.del_next = game.del_next;
    f.first_wild_at = game.first_wild_at;

    for(int i = 0; i < 10; ++i)
    {
        f.encore[i] = game.encore[i];
    }

    f.clark_drop = game.clark_drop;
    f.elodie_spot = int8_t(game.elodie_spot);
    f.elodie_x = int16_t(game.elodie_x);
    f.elodie_y = int16_t(game.elodie_y);
    f.cleanup = uint16_t(game.cleanup);
    f.cleanup_open = game.cleanup_open;
    f.del4 = int8_t(game.del4);
    f.lanterns = uint8_t(game.lanterns);
    f.del5 = int8_t(game.del5);
    f.thorn_code = uint8_t(game.thorn_code);
    f.thorn_gate = game.thorn_gate;
    f.thorn_seen = game.thorn_seen;
    f.golden_net = game.golden_net;
    f.finale = int8_t(game.finale);
    f.finale_tries = uint8_t(bn::min(game.finale_tries, 255));
    f.game_done = game.game_done;
    f.morning_after = game.morning_after;
    f.eagle_clues = uint8_t(game.eagle_clues);
    f.mom_thanks = game.mom_thanks;
    f.del_happy = uint8_t(game.del_happy);

    for(int i = 0; i < 8; ++i)
    {
        f.rematch_day[i] = int16_t(game.rematch_day[i]);
    }

    f.eagle_gone = int16_t(game.eagle_gone);
    f.eagle_seen_day = int16_t(game.eagle_seen_day);

    for(int i = 0; i < game_state::RESIDENTS; ++i)
    {
        f.res_day[i] = game.res_day[i];
        f.res_n[i] = game.res_n[i];
        f.res_told[i] = game.res_told[i];
        f.res_done[i] = game.res_done[i];
    }

    for(int i = 0; i < mon_data::ITEMS; ++i)
    {
        f.bag[i] = game.bag[i];
    }

    f.party_count = uint8_t(game.party.size());
    f.box_count = uint8_t(game.box.size());

    for(int i = 0; i < game.party.size(); ++i)
    {
        f.party[i] = game.party[i];
    }

    for(int i = 0; i < game.box.size(); ++i)
    {
        f.box[i] = game.box[i];
    }

    f.last_call_at = game.last_call_at;
    f.cam_next = game.cam_next;
    f.cam_tip = game.cam_tip;
    f.mom_dusk = int16_t(game.mom_dusk);
    f.mom_night = int16_t(game.mom_night);
    f.ride_home = int16_t(game.ride_home);
    f.dad_night = game.dad_night;
    f.pick_returned = game.pick_returned;
    f.mom_treats = game.mom_treats;
    f.mom_sister = game.mom_sister;
    f.found_lo = uint32_t(game.found);
    f.found_hi = uint32_t(game.found >> 32);
    game.fresh = false;

    int slot = head.slot;

    if(newest[slot] == -2)
    {
        scan(slot);   // which copy is newest: once, the first time this slot is written
    }

    // nothing changed since the last save: don't write it again
    f.sequence = 0;
    f.checksum = 0;
    uint32_t content = sum(f);

    if(newest[slot] >= 0 && content == last_sum[slot])
    {
        return;
    }

    int bank = newest[slot] == 0 ? 1 : 0;
    f.sequence = newest_seq[slot] + 1;
    f.checksum = sum(f);
    bn::sram::write_offset(f, bank_offset(slot, bank));
    newest[slot] = int8_t(bank);
    newest_seq[slot] = f.sequence;
    last_sum[slot] = content;
}

void erase(int slot)
{
    uint32_t zero = 0;
    bn::sram::write_offset(zero, bank_offset(slot, 0));
    bn::sram::write_offset(zero, bank_offset(slot, 1));
    newest[slot] = -1;
    newest_seq[slot] = 0;
    last_sum[slot] = 0;
}
}
