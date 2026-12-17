#include "encounters.h"
#include "trainers.h"

#include "bn_string.h"
#include "bn_memory.h"

namespace
{
    constexpr int GOAL_MAX = 256;   // the longest goal (Zone 7's lanterns) is 242
}
#include "mon_data.h"
#include "story.h"
#include "world_info.h"
#include "world_terrain_bin.h"
#include "world_zone_bin.h"

using namespace mon_data;

namespace
{
    enum terrain_bits
    {
        BACKDROP = 3, IN_WOODS = 4, BY_WOODS = 8, BY_POND = 16, BY_PLAY = 32, BY_SOCCER = 64
    };

    int terrain_at(int tx, int ty)
    {
        if(tx < 0 || ty < 0 || tx >= world_info::WIDTH || ty >= world_info::HEIGHT)
        {
            return 0;
        }

        return world_terrain_bin[ty * world_info::WIDTH + tx];
    }

    double rnd()
    {
        return rules_rng().get_int(1 << 30) / double(1 << 30);
    }

    // Wild critters match the zone's level range; outside the zones, the team's average level give or take 4
    int wild_level(int zone)
    {
        if(zone)
        {
            const mon_data::zone& z = ZONE_LIST[zone];
            return z.lo + roll(z.hi - z.lo + 1);
        }

        int total = 0, n = game.party.size();

        for(const critter& m : game.party)
        {
            total += m.level;
        }

        int avg = n ? (total + n / 2) / n : 5;
        int lv = avg - 4 + roll(9);
        return lv < 2 ? 2 : lv > 100 ? 100 : lv;
    }
}

int zone_at(int tx, int ty)
{
    if(tx < 0 || ty < 0 || tx >= world_info::WIDTH || ty >= world_info::HEIGHT)
    {
        return 0;
    }

    return world_zone_bin[ty * world_info::WIDTH + tx];
}

bool in_woods(int tx, int ty)
{
    return terrain_at(tx, ty) & IN_WOODS;
}

bool woods_near(int tx, int ty, int r)
{
    for(int dy = -r; dy <= r; ++dy)
    {
        for(int dx = -r; dx <= r; ++dx)
        {
            if(terrain_at(tx + dx, ty + dy) & IN_WOODS)
            {
                return true;
            }
        }
    }

    return false;
}

bool is_road(int tx, int ty)
{
    return terrain_at(tx, ty) & 128;
}

int backdrop_at(int tx, int ty)
{
    return terrain_at(tx, ty) & BACKDROP;
}

bool wild_encounter(int tx, int ty, bool grass, critter& foe, int& backdrop)
{
    int t = terrain_at(tx, ty);
    bool woods = t & IN_WOODS;

    if(woods)
    {
        game.woods_steps = (game.woods_steps < 0 ? WOODS_CALM : game.woods_steps) + 1;
    }

    bool ready = woods ? game.woods_steps > WOODS_CALM : grass;
    bool standing = false;

    for(const critter& m : game.party)
    {
        standing |= m.hp > 0;
    }

#ifdef TEST_ENCOUNTER
    if(! (ready && standing))
#else
    // encounterRate: more critters come out at night in the grass, more in the woods too
    int rate = woods ? (is_night() ? 80 : WOODS_PERMILLE) : (is_night() ? 180 : ENCOUNTER_PERMILLE);

    if(! (ready && standing && rnd() * 1000 < rate))
#endif
    {
        return false;
    }

    if(woods)
    {
        game.woods_steps = 0;
    }

    // each zone has its own grass critters: toads by the woods, herons and beavers by the pond, butterflies
    // and puffs by the playground, moles and worms by the soccer field
    int zone = zone_at(tx, ty);
    const table& tb = woods ? mon_data::WOODS[zone] : mon_data::GRASS[zone];
    double weights[16];
    double total = 0;

    for(int i = 0; i < tb.count && i < 16; ++i)
    {
        int sp = tb.rows[i].species;
        double w = tb.rows[i].weight;

        if(! woods)
        {
            if(t & BY_WOODS)
            {
                w *= WOODS_EDGE_WEIGHT[sp] / 10.0;
            }

            if(t & BY_POND)
            {
                w *= POND_EDGE_WEIGHT[sp] / 10.0;
            }

            if(t & BY_PLAY)
            {
                w *= PLAY_EDGE_WEIGHT[sp] / 10.0;
            }

            if(t & BY_SOCCER)
            {
                w *= SOCCER_EDGE_WEIGHT[sp] / 10.0;
            }
        }

        if(woods && zone == 7)
        {
            // woodsTable: the Dark Forest counts the night itself (night critters x1.6, the rest x0.5; the
            // night-only ones only come out at night, unless Old Conrad's MOON CHARM brings them out a bit by day)
            bool moon = game.bag[IT_MOON_CHARM];
            bool nc = sp == SP_BANDITAIL || sp == SP_POSSUMBRA || sp == SP_YIPYOTE || sp == SP_WHOOLET ||
                      sp == SP_FLITTERBAT || sp == SP_PROWLPAW || sp == SP_PEEPLING;
            bool only = sp == SP_YIPYOTE || sp == SP_PROWLPAW || sp == SP_PEEPLING;
            double k = is_night() ? (nc ? 1.6 : 0.5) : only ? (moon ? 1.6 / 3 : 0) : 1;

            if(nc && moon)
            {
                k *= 1.5;
            }

            w *= k;
        }
        else if(is_night())
        {
            w *= NIGHT_WEIGHT[sp] / 10.0;   // rollEncounter: glowbugs come out, birds go to bed
        }

        weights[i] = w;
        total += w;
    }

    double r = rnd() * total;
    int species = SP_COTTONHOP;

    for(int i = 0; i < tb.count && i < 16; ++i)
    {
        r -= weights[i];

        if(r <= 0)
        {
            species = tb.rows[i].species;
            break;
        }
    }

    foe = make_critter(species, wild_level(zone));
    backdrop = t & BACKDROP;
    if(! game.first_wild)
    {
        game.first_wild_at = game.day * 1440 + game.clock;
    }

    game.first_wild = true;
    return true;
}

const char* zone_goal()
{

    // zones.js ZONE_GOALS (the zones whose bosses the port has so far)
    if(game.zone <= 1)
    {
        return ! trainers::boss_beaten("nina")
            ? "Something is spooking the bunnies. Find Jonas. Maybe his sister Nina knows where he is. She runs in the back yards between Fawn and Fairview."
            : "Find Jonas on Nina's bike, behind the houses at the pond end of Fawn Dr.";
    }

    if(game.zone == 2)
    {
        return ! trainers::boss_beaten("rhett")
            ? "Find Desmond in the middle of Fawn Dr. His little brother Rhett zooms around on a scooter by the trees on the east side. Maybe he knows where Desmond is."
            : ! trainers::boss_beaten("desmond") ? "Follow the walkie-talkie static to find Desmond. It gets louder when you get close!"
            : "Go home and tell Dad about Desmond!";
    }

    if(game.zone == 3)
    {
        return ! trainers::boss_beaten("toby")
            ? "Go to Fairview Dr, the street west of Fawn. Bobby's little brother Toby always gets left behind. He hides behind a house near the corner with Fawn. Maybe he knows where Bobby is."
            : ! trainers::boss_beaten("bobby") ? "Follow the THUNK of Bobby's lacrosse ball. It gets louder when you get close!"
            : "Go home and tell Dad about Bobby!";
    }

    if(game.zone == 4)
    {
        if(birdhouse_count() < 5)
        {
            BN_DATA_EWRAM_BSS static bn::string<GOAL_MAX> goal;
            goal = "Find Miss Greta, the fishing lady, in Fawn Pond Park down Holt Terrace. The park sign and the birdhouses can help. Birdhouses checked: ";
            goal.push_back(char('0' + birdhouse_count()));
            goal.append(" of 5.");
            return goal.c_str();
        }

        return ! trainers::boss_beaten("greta")
            ? "You checked all five birdhouses! Miss Greta fishes at the end of the pier. Go battle her!"
            : "Go home and tell Dad about Miss Greta!";
    }

    if(game.zone == 5)
    {
        return ! game.clark_drop
            ? "Clark is bringing Elodie and Lena to the new playground on the north and west side. Go north on Fairview Dr and turn left at the playground lane!"
            : ! trainers::boss_beaten("lena") ? "Lena is drawing at the picnic table at the playground. Battle her. Maybe she knows where Elodie is hiding!"
            : ! trainers::boss_beaten("elodie") ? "Elodie is hiding at the playground to prank you. Check the slide, the tube and the swings!"
            : "Go home and tell Dad about Elodie!";
    }

    if(game.zone == 6)
    {
        if(! trainers::boss_beaten("iona"))
        {
            return "Remy and Iona are at the soccer field on the north and east side. Iona runs laps on the track. Step into her lane to stop her!";
        }

        if(! trainers::boss_beaten("remy"))
        {
            int got = __builtin_popcount(game.cleanup);

            if(! game.cleanup_open)
            {
                return "Remy is practicing at the south goal of the soccer field. Go talk to him!";
            }

            if(got < world_info::GEAR_COUNT)
            {
                BN_DATA_EWRAM_BSS static bn::string<GOAL_MAX> goal;
                goal = "Help Remy clean up the soccer field: pick up every ball and cone (";
                goal.append(bn::to_string<4>(got));
                goal.append(" of ");
                goal.append(bn::to_string<4>(world_info::GEAR_COUNT));
                goal.append("). Some got kicked outside the fence!");
                return goal.c_str();
            }

            return "The field is clean! Go battle Remy at the south goal.";
        }

        return "Go home and tell Dad about Remy!";
    }

    if(game.game_done)
    {
        // postgameGoal: the Libertalon hunt
        constexpr const char* DONE = "You saved the neighborhood! Keep exploring and fill your Field Guide.";
        int n = __builtin_popcount(game.eagle_clues);

        if(eagle_caught())
        {
            return DONE;
        }

        if(eagle_ready())
        {
            return game.seen & (uint64_t(1) << mon_data::SP_LIBERTALON)
                ? "LIBERTALON lands where the pier meets the shore at Fawn Pond, in the morning (before noon). Bring your GOLDEN NET!"
                : "The giant eagle lands where the pier meets the shore at Fawn Pond, in the morning (before noon). Bring your GOLDEN NET!";
        }

        if(! n)
        {
            return "You saved the neighborhood! Keep exploring and fill your Field Guide. Your old rivals want rematches, too!";
        }

        BN_DATA_EWRAM_BSS static bn::string<GOAL_MAX> goal;
        goal = "Rematch the 8 badge bosses to learn about the mystery critter. Mystery Critter Clues: ";
        goal.push_back(char('0' + n));
        goal.append(" of 8.");
        return goal.c_str();
    }

    if(game.zone == 8 && game.finale == 1)
    {
        return "Delaney called. Meet her in the back yard, behind your house. Tonight. One last battle!";
    }

    if(game.zone == 8)
    {
        bool open = game.thorn_gate || trainers::boss_beaten("thornton");

        if(! trainers::boss_beaten("thornton") && ! open && ! game.thorn_seen)
        {
            return "Find Mr. Thornton, the guy with the shiny red car, on the Starlight cul-de-sac on the west side. Take Holt "
                   "Terrace to its end and follow the dirt path to Starlight Drive. Listen for his car's BEEP BEEP!";
        }

        if(! trainers::boss_beaten("thornton") && ! open)
        {
            BN_DATA_EWRAM_BSS static bn::string<GOAL_MAX> goal;
            goal = "Mr. Thornton's gate is locked! Find the 4 numbers of the gate code: ";
            constexpr int CODE[4] = { 0, 6, 0, 3 };

            for(int i = 0; i < 4; ++i)
            {
                if(i)
                {
                    goal.push_back(' ');
                }

                goal.push_back((game.thorn_code & (1 << i)) ? char('0' + CODE[i]) : '_');
            }

            goal.append(". Check by his gate and his sign, ask Dog Walker Lulu, and beat his guard Ike.");
            return goal.c_str();
        }

        return ! trainers::boss_beaten("thornton") ? "The gate is open! Go battle Mr. Thornton in his driveway."
            : "Go home and tell Dad about Mr. Thornton!";
    }

    if(game.zone == 7)
    {
        int lit = __builtin_popcount(game.lanterns);

        if(lit < 3)
        {
            BN_DATA_EWRAM_BSS static bn::string<GOAL_MAX> goal;
            goal = "Find Old Conrad in the Dark Forest, the woods in the bottom left. His trail starts at the KEEP OUT sign at the "
                   "edge of the woods, west of where Fairview Dr meets Fawn Dr. Light his three trail lanterns with the HEADLAMP. "
                   "Lanterns lit: ";
            goal.append(bn::to_string<4>(lit));
            goal.append(" of 3.");
            return goal.c_str();
        }

        return ! trainers::boss_beaten("conrad") ? "All three lanterns are lit! Follow the trail to Old Conrad's cabin, deep in the Dark Forest. Go battle him!"
            : "Go home and tell Dad about Old Conrad!";
    }

    return "Explore the neighborhood and find out what's going on with the wild critters.";
}

int birdhouse_count()
{
    return __builtin_popcount(game.birdhouses);
}

bool fish_bite()
{
    return rnd() < (game.bag[IT_GOOD_ROD] ? 0.85 : 0.65);   // biteChance
}

critter roll_fish(int tx, int ty)
{
    // mons.js fishTable: FISH_ENCOUNTERS, or GOOD_FISH with the GOOD ROD (a Zapeel too once Zone 8 is open)
    struct row { int species, weight; };
    constexpr row PLAIN[] = { { SP_SUNNYFIN, 60 }, { SP_PINCHWICK, 40 } };
    constexpr row GOOD[] = { { SP_SUNNYFIN, 38 }, { SP_PINCHWICK, 30 }, { SP_STILTBEAK, 18 }, { SP_DAMBIT, 14 }, { SP_ZAPEEL, 8 } };
    bool good = game.bag[IT_GOOD_ROD];
    const row* table = good ? GOOD : PLAIN;
    int count = good ? (game.zone >= 8 ? 5 : 4) : 2;
    int total = 0;

    for(int i = 0; i < count; ++i)
    {
        total += table[i].weight;
    }

    double r = rnd() * total;
    int species = SP_SUNNYFIN;

    for(int i = 0; i < count; ++i)
    {
        r -= table[i].weight;

        if(r <= 0)
        {
            species = table[i].species;
            break;
        }
    }

    return make_critter(species, wild_level(zone_at(tx, ty)));
}

void turn_back_lines(script& s)
{
    constexpr const char* FIRST[3] = {
        "Whoa, buddy! That's too far for now.", "Hey, Fletcher! You're getting too far from home.", "Hold on, buddy! Not that way yet."
    };
    int open = game.zone < 1 ? 1 : game.zone > ZONES ? ZONES : game.zone;
    bn::string<GOAL_MAX + 64> stay("Stay around ");
    stay.append(ZONE_LIST[open].name);
    stay.append(" for now. ");
    stay.append(zone_goal());
    s.say({ FIRST[roll(3)], stay });
}
