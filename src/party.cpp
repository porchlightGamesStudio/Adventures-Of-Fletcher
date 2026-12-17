#include "party.h"

using namespace mon_data;

namespace
{
    bn::random rng;
}

bn::random& rules_rng()
{
    return rng;
}

int roll(int n)
{
    return n > 0 ? rng.get_int(n) : 0;
}

stats stats_at(int species, int level, int phase)
{
    const mon& d = MON_LIST[species];
    // Math.floor((2 * b * k * level) / 100), in doubles like JavaScript (1.15 is not exact, and it shows)
    constexpr double BOOST[3] = { 1, 1.15, 1.3 };
    double k = d.phases ? BOOST[d.phase_label[phase]] : 1;
    auto base = [&](int b) { return int((2.0 * b * k * level) / 100); };
    return stats { base(d.hp) + level + 10, base(d.atk) + 5, base(d.def) + 5, base(d.spd) + 5 };
}

int max_hp(const critter& m)
{
    return stats_at(m.species, m.level, m.phase).hp;
}

int xp_for(int level)
{
    return level * level * level;
}

int phase_for(int species, int level)
{
    const mon& d = MON_LIST[species];
    int p = 0;

    for(int i = 0; i < d.phases; ++i)
    {
        if(level >= d.phase_level[i])
        {
            p = i;
        }
    }

    return p;
}

int art_of(const critter& m)
{
    return MON_LIST[m.species].art[m.phase < 3 ? m.phase : 0];
}

const char* phase_label(const critter& m)
{
    const mon& d = MON_LIST[m.species];
    return d.phases ? PHASE_LABELS[d.phase_label[m.phase]] : "";
}

const char* critter_name(const critter& m)
{
    return MON_LIST[m.species].name;
}

critter make_critter(int species, int level)
{
    const mon& d = MON_LIST[species];
    critter m;
    m.species = uint8_t(species);
    m.level = uint8_t(level);
    m.phase = uint8_t(phase_for(species, level));

    // every move learned by this level (and each phase's move), the last four kept, no repeats
    uint8_t learned[24];
    int n = 0;

    auto add = [&](int mv)
    {
        for(int i = 0; i < n; ++i)
        {
            if(learned[i] == mv)
            {
                return;   // new Set() keeps the first place
            }
        }

        if(n < 24)
        {
            learned[n++] = uint8_t(mv);
        }
    };

    for(int i = 0; i < d.learn_count; ++i)
    {
        if(d.learnset[i].level <= level)
        {
            add(d.learnset[i].move);
        }
    }

    for(int i = 1; i <= m.phase && i < d.phases; ++i)
    {
        if(d.phase_move[i] != NONE)
        {
            add(d.phase_move[i]);
        }
    }

    int first = n > 4 ? n - 4 : 0;

    for(int i = first; i < n; ++i)
    {
        m.moves[m.move_count] = learned[i];
        m.pp[m.move_count] = MOVE_LIST[learned[i]].pp;
        ++m.move_count;
    }

    m.xp = xp_for(level);
    m.hp = int16_t(max_hp(m));
    return m;
}

bool heal_critter(critter& m)
{
    int max = max_hp(m);
    bool hurt = m.hp < max;
    m.hp = int16_t(max);

    for(int i = 0; i < m.move_count; ++i)
    {
        m.pp[i] = MOVE_LIST[m.moves[i]].pp;
    }

    return hurt;
}
