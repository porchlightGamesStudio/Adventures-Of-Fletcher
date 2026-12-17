// Adventures of Fletcher: GBA port.
// The whole neighborhood streams in as Fletcher walks (see world_map.cpp).

#include "bn_core.h"
#include "bn_keypad.h"
#include "bn_sprite_ptr.h"
#include "bn_algorithm.h"
#include "bn_vector.h"
#include "bn_assert.h"

#include <new>

#include "bn_sprite_items_fletcher.h"
#include "bn_sprite_items_tw_ray.h"
#include "bn_sprite_items_st_gate.h"
#include "bn_sprite_items_eagle_perch.h"
#include "bn_sprite_items_zap.h"
#include "bn_sprite_items_fletcher_run.h"
#include "bn_sprite_items_fletcher_bike.h"
#include "bn_sprite_items_owfx.h"

#include "world_info.h"
#include "world_map.h"
#include "world_grass_bin.h"
#include "world_props_bin.h"
#include "dialog.h"
#include "room_view.h"
#include "room_info.h"
#include "bn_string.h"
#include "bn_optional.h"
#include "bn_bg_palettes.h"
#include "bn_sprite_palettes.h"
#include "bn_random.h"
#include "bn_sprite_items_mom.h"
#include "bn_sprite_items_dad.h"
#include "bn_sprite_items_delaney.h"
#include "people.h"
#include "night_lights.h"
#include "story.h"
#include "input.h"
#include "battle.h"
#include "encounters.h"
#include "mon_data.h"
#include "save.h"
#include "faces.h"
#include "resident_data.h"
#include "bn_sprite_items_mom_car.h"
#include "bn_sprite_items_clark_car.h"
#include "bn_sprite_items_music_note.h"
#include "bn_sprite_text_generator.h"
#include "fonts.h"
#include "intro.h"
#include "opening.h"
#include "title.h"
#include "menu.h"
#include "sound.h"
#include "trainers.h"
#include "trainer_data.h"
#include "bn_sprite_items_exclaim.h"
#include "bn_sprite_items_glint.h"
#include "bn_sprite_items_pouch.h"
#include "item_points.h"
#include "ledges.h"

// Playtesting: 99 Level Candies behind the guitar amp at home. Set to 0 (or remove) for the final build.
#define PLAYTEST_CANDY_STASH 1
#include "sign.h"
#include "street_data.h"
#include "world_street_bin.h"

#ifndef START_LEVEL
#define START_LEVEL 5
#endif

#ifdef PROFILE_CPU
// (tools/gba_snap.py --peek cpu_now cpu_max) the main loop's CPU use, per mille of a frame
extern "C" { volatile int cpu_now = 0; volatile int cpu_max = 0; }
#endif

namespace
{
    constexpr int TILE = 16;
    constexpr int WORLD_W = world_info::WIDTH * TILE;
    constexpr int WORLD_H = world_info::HEIGHT * TILE;

    // the map's prop at a tile; 0 off the map's edge
    int prop_at(int x, int y)
    {
        if(x < 0 || y < 0 || x >= world_info::WIDTH || y >= world_info::HEIGHT)
        {
            return 0;
        }

        return world_props_bin[y * world_info::WIDTH + x];
    }
    // Web game: WALK_MS = 230, RUN_MS = 120 per tile. Here a step moves a whole number of pixels every frame
    // (uneven 1-2 px or 2-3 px steps read as judder on the GBA): walk 1 px/frame (268 ms a tile),
    // run 2 px/frame (134 ms a tile, a bit slower than the web game).
    constexpr int WALK_FRAMES = 16;
    constexpr int RUN_FRAMES = 8;
    // BIKE_MS = 85 there: 4 px a frame here (67 ms a tile), the nearest whole-pixel speed
    constexpr int BIKE_FRAMES = 4;
    // Walk cycle runs at 8 fps there (7.5 GBA frames per step); the clock counts in half frames.
    constexpr int ANIM_HALF_FRAMES = 15;

    // Same layout as the web game's sheet: rows down, up, left, right; 3 frames each (dir is in people.h).
    constexpr int WALK_CYCLE[4] = { 1, 0, 2, 0 };

    // Sprite stacking within background priority 3, around the walker's own z (lower z draws on top).
    constexpr int Z_BLADES = -2, Z_GRASS_OVER = -1, Z_RUSTLE = 1;

    // owfx frames (web game's OWFX): rustle k, grass over legs 20+k, blades 40-43
    constexpr int FX_OVER = 20, FX_BLADES = 40;
    constexpr int RUSTLE_FRAMES = 8;           // 130 ms
    constexpr int BLADE_FRAME_TICKS = 4;       // 14 fps

    int floor_div(int a, int b)
    {
        return a >= 0 ? a / b : -((-a + b - 1) / b);
    }

    // 0 = not tall grass, else 1 + the tile's place k in the grass block
    int grass_at(int tx, int ty)
    {
        if(tx < 0 || ty < 0 || tx >= world_info::WIDTH || ty >= world_info::HEIGHT)
        {
            return 0;
        }

        return world_grass_bin[ty * world_info::WIDTH + tx];
    }

    struct cell
    {
        int x, y;
    };

    // The web game's tall grass (Overworld.updateGrass): blades drawn over a walker's legs, and a rustle
    // plus flicked-up blades on each grass tile they step into.
    class tall_grass
    {

    public:
        tall_grass()
        {
            for(int i = 0; i < 4; ++i)
            {
                _over.push_back(_make(Z_GRASS_OVER));
                _rustle.push_back(_make(Z_RUSTLE));
                _blades.push_back(_make(Z_BLADES));
            }
        }

        // cx, cy: world pixel of the walker's tile center (the web game's sprite x, y)
        void update(int cx, int cy, int view_x, int view_y, int z)
        {
            for(int i = 0; i < 4; ++i)
            {
                _over[i].set_z_order(z + Z_GRASS_OVER);
                _rustle[i].set_z_order(z + Z_RUSTLE);
                _blades[i].set_z_order(z + Z_BLADES);
            }

            shade(_over[0]);   // they all share the owfx palette

            int x0 = floor_div(cx - 5, TILE), x1 = floor_div(cx + 5, TILE);

            // blades over the legs
            int used = 0;
            for(int ty = floor_div(cy + 2, TILE); ty <= floor_div(cy + 7, TILE); ++ty)
            {
                for(int tx = x0; tx <= x1; ++tx)
                {
                    if(int g = grass_at(tx, ty); g && used < 4)
                    {
                        bn::sprite_ptr& s = _over[used++];
                        s.set_tiles(bn::sprite_items::owfx.tiles_item(), FX_OVER + g - 1);
                        _place(s, tx, ty, view_x, view_y);
                        s.set_visible(true);
                    }
                }
            }

            for(int i = used; i < 4; ++i)
            {
                _over[i].set_visible(false);
            }

            // grass tiles the walker touches now; newly touched ones rustle
            bn::vector<cell, 8> now;
            for(int ty = floor_div(cy - 6, TILE); ty <= floor_div(cy + 7, TILE); ++ty)
            {
                for(int tx = x0; tx <= x1; ++tx)
                {
                    if(grass_at(tx, ty) && ! now.full())
                    {
                        now.push_back({ tx, ty });
                    }
                }
            }

            if(_started)
            {
                for(const cell& c : now)
                {
                    bool was = false;
                    for(const cell& p : _was)
                    {
                        was |= p.x == c.x && p.y == c.y;
                    }

                    if(! was)
                    {
                        _step(c);
                    }
                }
            }

            _was = now;
            _started = true;

            for(int i = 0; i < 4; ++i)
            {
                if(_rustle_left[i] && --_rustle_left[i] == 0)
                {
                    _rustle[i].set_visible(false);
                }

                if(_blade_tick[i])
                {
                    int t = ++_blade_tick[i];

                    if(t >= 4 * BLADE_FRAME_TICKS)
                    {
                        _blade_tick[i] = 0;
                        _blades[i].set_visible(false);
                    }
                    else
                    {
                        _blades[i].set_tiles(bn::sprite_items::owfx.tiles_item(), FX_BLADES + t / BLADE_FRAME_TICKS);
                    }
                }

                if(_rustle_left[i])
                {
                    _place(_rustle[i], _fx_cell[i].x, _fx_cell[i].y, view_x, view_y);
                }

                if(_blade_tick[i])
                {
                    _place(_blades[i], _fx_cell[i].x, _fx_cell[i].y, view_x, view_y);
                }
            }
        }

    private:
        bn::vector<bn::sprite_ptr, 4> _over;
        bn::vector<bn::sprite_ptr, 4> _rustle;
        bn::vector<bn::sprite_ptr, 4> _blades;
        int _rustle_left[4] = {};
        int _blade_tick[4] = {};
        cell _fx_cell[4] = {};
        int _next_fx = 0;
        bn::vector<cell, 8> _was;
        bool _started = false;

        static bn::sprite_ptr _make(int z)
        {
            bn::sprite_ptr s = bn::sprite_items::owfx.create_sprite(0, 0);
            s.set_z_order(z);
            s.set_visible(false);
            return s;
        }

        static void _place(bn::sprite_ptr& s, int tx, int ty, int view_x, int view_y)
        {
            s.set_position(tx * TILE + TILE / 2 - view_x - 120, ty * TILE + TILE / 2 - view_y - 80);
        }

        void _step(const cell& c)
        {
            int i = _next_fx;
            _next_fx = (_next_fx + 1) % 4;
            _fx_cell[i] = c;

            int g = grass_at(c.x, c.y);
            _rustle[i].set_tiles(bn::sprite_items::owfx.tiles_item(), g - 1);
            _rustle[i].set_visible(true);
            _rustle_left[i] = RUSTLE_FRAMES;

            _blades[i].set_tiles(bn::sprite_items::owfx.tiles_item(), FX_BLADES);
            _blades[i].set_visible(true);
            _blade_tick[i] = 1;
        }
    };

    // setupCleanup: the balls and cones already picked up for Remy stay gone; the balls the critters kicked away are
    // out until Remy is beaten
    void dress_world(world_map& w)
    {
        bool strays = game.zone >= 6 && ! trainers::boss_beaten("remy");

        for(int i = 0; i < world_info::GEAR_COUNT; ++i)
        {
            const world_info::gear_spot& g = world_info::GEAR[i];
            bool got = game.cleanup & (1 << i);

            if(g.stray ? strays && ! got : got)
            {
                w.set_override(g.x, g.y, g.stack, g.stray);
            }
        }

        // setupDeep: Conrad's lanterns that Fletcher lit stay lit
        for(int i = 0; i < 3; ++i)
        {
            if(game.lanterns & (1 << i))
            {
                const world_info::lantern_spot& l = world_info::LANTERNS[i];
                w.set_override(l.x, l.y - 1, l.lit_stack, false, 1);
            }
        }
    }

    // ---- Mr. Thornton's locked gates and the gate code (Version 103): 0-6-0-3, "zero to sixty in three"
    constexpr int THORN_CODE[4] = { 0, 6, 0, 3 };

    // thorntonGateOpen
    bool thorn_gate_open()
    {
        return game.thorn_gate || trainers::boss_beaten("thornton");
    }

    bool code_done()
    {
        return (game.thorn_code & 15) == 15;
    }

    // codeShown: "0 _ 0 _"
    bn::string<16> code_shown()
    {
        bn::string<16> out;

        for(int i = 0; i < 4; ++i)
        {
            if(i)
            {
                out.push_back(' ');
            }

            out.push_back((game.thorn_code & (1 << i)) ? char('0' + THORN_CODE[i]) : '_');
        }

        return out;
    }

    // gateShut: the shut gates (the front one, the driveway one) and the package in front of them
    bool gate_shut(int x, int y)
    {
        if(game.zone < 8 || thorn_gate_open())
        {
            return false;
        }

        return (y == 213 && (x == 14 || x == 15)) || (x == 31 && y >= 209 && y <= 211) || (x == 18 && y == 214);
    }

    // learnDigit: writes number i of the code down; the lines that say so
    int learn_digit(int i, bn::string<64>* lines)
    {
        bool had = game.thorn_code & (1 << i);
        game.thorn_seen = true;
        game.thorn_code |= 1 << i;
        sound::play(sound::fx::SFX_ITEM);
        lines[0] = had ? "Fletcher already wrote that one down. The code so far: " : "Fletcher wrote it down. The gate code so far: ";
        lines[0].append(code_shown());

        if(! had && code_done())
        {
            lines[1] = "That's all four numbers! Time to try the keypad by the gate.";
            return 2;
        }

        return 1;
    }

    // the trail lantern at a tile (its hook, or the lantern over it), or -1
    int lantern_at(int tx, int ty)
    {
        for(int i = 0; i < 3; ++i)
        {
            const world_info::lantern_spot& l = world_info::LANTERNS[i];

            if(l.x == tx && (l.y == ty || l.y - 1 == ty))
            {
                return i;
            }
        }

        return -1;
    }

    // the cleanup spot at a tile that still needs picking up (cleanupOpen), or -1
    int gear_open(int tx, int ty)
    {
        if(! game.cleanup_open || trainers::boss_beaten("remy"))
        {
            return -1;
        }

        for(int i = 0; i < world_info::GEAR_COUNT; ++i)
        {
            if(world_info::GEAR[i].x == tx && world_info::GEAR[i].y == ty && ! (game.cleanup & (1 << i)))
            {
                return i;
            }
        }

        return -1;
    }

    // a stray ball that isn't out on the map (picked up, or the job is over): nothing to see there
    bool gear_gone(int tx, int ty)
    {
        for(int i = 0; i < world_info::GEAR_COUNT; ++i)
        {
            const world_info::gear_spot& g = world_info::GEAR[i];

            if(g.x == tx && g.y == ty)
            {
                return (game.cleanup & (1 << i)) || (g.stray && (game.zone < 6 || trainers::boss_beaten("remy")));
            }
        }

        return false;
    }

    // What A shows when Fletcher faces something (the web game's examineProp, mailboxes and parked cars so far).
    void examine(dialog& talk, int tx, int ty)
    {
        if(tx < 0 || ty < 0 || tx >= world_info::WIDTH || ty >= world_info::HEIGHT)
        {
            return;
        }

        int prop = world_props_bin[ty * world_info::WIDTH + tx];

        // Mr. Thornton's keypad, package and gates (thorntonProp, keypad, parcelNote)
        if(game.zone >= 8 && tx == 16 && ty == 213)
        {
            if(thorn_gate_open())
            {
                talk.say({ "A keypad on the hedge. The little light is green. The gate is open." });
            }
            else if(! code_done())
            {
                game.thorn_seen = true;
                bn::string<64> knows("It needs 4 numbers. Fletcher knows: ");
                knows.append(code_shown());
                talk.say({ "A keypad on the hedge. A little screen says: ENTER CODE.", knows, "Better find the rest of the code!" });
            }
            else
            {
                game.thorn_gate = true;
                sound::play(sound::fx::SFX_DOOR);
                talk.say({ "A keypad on the hedge. A little screen says: ENTER CODE.", "Fletcher typed 0... 6... 0... 3...",
                           "BEEP BOOP! The light turns green.", "Click! Clank! The gates swing open!",
                           "0-6-0-3... Zero to sixty in three seconds!", "Of course that's his code.",
                           "Fletcher carried the big package inside the gate for Mr. Thornton." });
            }

            return;
        }

        if(game.zone >= 8 && tx == 18 && ty == 214 && ! thorn_gate_open())
        {
            if(game.thorn_code & 1)
            {
                talk.say({ "A big package for Mr. Thornton. The label says the gate code starts with 0." });
            }
            else
            {
                bn::string<64> learned[2];
                int n = learn_digit(0, learned);
                bn::string_view lines[4] = { "A big package sits by the gate. It's for Mr. Thornton.",
                                             "The label says: \"LEAVE AT GATE. Gate code starts with 0.\"", learned[0], learned[1] };
                talk.say_views(lines, 2 + n);
            }

            return;
        }

        bool front_gate = ty == 213 && (tx == 14 || tx == 15), drive_gate = tx == 31 && ty >= 209 && ty <= 211;

        if(game.zone >= 8 && (front_gate || drive_gate))
        {
            if(thorn_gate_open())
            {
                talk.say({ "The gate is wide open." });
            }
            else
            {
                talk.say({ "A tall iron gate with gold tips. It's locked tight!",
                           front_gate ? "There's a keypad on the hedge, right next to it." : "The keypad is at the front gate, around the corner." });
            }

            return;
        }

        if(prop == world_info::PROP_HOME_MAILBOX)
        {
            talk.say({ "The mailbox says: THE BOHLES. 710 Fawn Dr." });
        }
        else if(prop == world_info::PROP_MAILBOX)
        {
            constexpr const char* LINES[] = {
                "A mailbox. There's a pizza coupon sticking out.",
                "A mailbox with a little cardinal painted on the side.",
                "A mailbox. Reading other people's mail is a no-no!",
                "A mailbox. Somebody stuck a pumpkin sticker on it."
            };
            talk.say({ LINES[(tx * 7 + ty * 3) % 4] });
        }
        else if(prop == world_info::PROP_HYDRANT)
        {
            talk.say({ "A fire hydrant. Pepper would LOVE this thing." });
        }
        else if(prop == world_info::PROP_BENCH)
        {
            talk.say({ "A park bench. You sit for a second...", "Okay, that's enough resting. Adventure time!" });
        }
        else if(prop == world_info::PROP_PARK_SIGN)
        {
            if(game.zone >= 4 && ! trainers::boss_beaten("greta"))
            {
                talk.say({ "FAWN POND PARK", "Trails, birdhouses, and fishing off the pier. Please keep critters wild!",
                           "A note is taped to the sign: \"Jumpy fish? Ask the fishing lady, Miss Greta! Check on the five birdhouses, then find her on the pier.\"" });
            }
            else
            {
                talk.say({ "FAWN POND PARK", "Trails, birdhouses, and fishing off the pier. Please keep critters wild!" });
            }
        }
        else if(prop == world_info::PROP_CATTAILS)
        {
            talk.say({ "Cattails sway at the edge of the pond. A dragonfly zips past." });
        }
        else if(prop == world_info::PROP_POND)
        {
            talk.say({ "The pond is calm. The fishing pier would be a great spot to cast a line." });
        }
        else if(prop == world_info::PROP_PUMPKINS)
        {
            talk.say({ "Pumpkins! Somebody's ready for Halloween." });
        }
        else if(prop == world_info::PROP_MUMS)
        {
            talk.say({ "A pot of fall mums. They smell kind of spicy." });
        }
        else if(prop == world_info::PROP_LAMP)
        {
            talk.say({ is_night() ? "The street lamp hums. Moths are dancing around the light." : "A street lamp. It turns on when it gets dark." });
        }
        else if(prop >= world_info::PROP_ST_SIGN)
        {
            // thorntonProp
            bool won = trainers::boss_beaten("thornton");

            switch(prop)
            {
            case world_info::PROP_ST_SIGN:
                game.thorn_seen = true;

                if((game.thorn_code & 4) || thorn_gate_open())
                {
                    if(thorn_gate_open())
                    {
                        talk.say({ "THORNTON", "A shiny brass sign on a stone post. Fancy!" });
                    }
                    else
                    {
                        talk.say({ "THORNTON", "A shiny brass sign on a stone post. Fancy!", "The sticky note on the back still says the third number is 0." });
                    }
                }
                else
                {
                    bn::string<64> learned[2];
                    int n = learn_digit(2, learned);
                    bn::string_view lines[6] = { "THORNTON", "A shiny brass sign on a stone post. Fancy!", "There's a yellow sticky note stuck on the back...",
                                                 "\"Gate code, 3rd number: 0. Don't forget it AGAIN! -S\"", learned[0], learned[1] };
                    talk.say_views(lines, 4 + n);
                }
                break;
            case world_info::PROP_ST_CAR:
                if(won)
                {
                    talk.say({ "Mr. Thornton's shiny red electric car. Not a single spark on it now.", "You can see yourself in the paint!" });
                }
                else
                {
                    talk.say({ "Mr. Thornton's shiny red electric car. Whoa!", "Little sparks crackle on the paint. The critters keep zapping it!", "BEEP BEEP! BEEP BEEP!" });
                }
                break;
            case world_info::PROP_ST_GARAGE:
                if(tx == 23)
                {
                    talk.say({ "A car charger on the garage wall. A little green light blinks.", "It plugs right into the shiny red car." });
                }
                else
                {
                    talk.say({ "A garage with two big doors. It's so clean, you could eat off the floor!" });
                }
                break;
            case world_info::PROP_ST_HOUSE:
                if(ty == 200 && (tx == 14 || tx == 15))
                {
                    if(won)
                    {
                        talk.say({ "Ding dong! Mr. Thornton waves from the driveway.", "\"Come see the car anytime!\"" });
                    }
                    else
                    {
                        talk.say({ "Ding dong! ...Nobody answers.", "A voice from the driveway: \"Over HERE, kid! By the car!\"" });
                    }
                }
                else
                {
                    talk.say({ "The biggest house on the whole street. Solar panels shine on the roof!" });
                }
                break;
            case world_info::PROP_ST_FOUNTAIN: talk.say({ "A fancy fountain. Water splashes out of a stone bowl.", "Somebody tossed shiny pennies in it for good luck." }); break;
            case world_info::PROP_ST_LAMP: talk.say({ "A fancy black lamp post with a gold lantern on top." }); break;
            case world_info::PROP_ST_TOPIARY: talk.say({ "A bush trimmed into a perfect ball. How does he DO that?" }); break;
            case world_info::PROP_ST_HEDGE: talk.say({ "A tall hedge, trimmed perfectly flat on top. Not one leaf sticks out." }); break;
            default: break;
            }
        }
        else if(prop >= world_info::PROP_CB_LANTERN)
        {
            // cabinProp (a dark lantern is lit in the overworld loop)
            bool conrad = trainers::boss_beaten("conrad");

            switch(prop)
            {
            case world_info::PROP_CB_LANTERN:
                talk.say({ __builtin_popcount(game.lanterns) >= 3 ? "Conrad's lantern glows warm. The trail is easy to see now."
                                                                  : "Conrad's lantern glows warm. Find the other lanterns along the trail!" });
                break;
            case world_info::PROP_CB_KEEPOUT:
                if(conrad)
                {
                    talk.say({ "A crooked old sign:", "\"PRIVATE WOODS. KEEP OUT! -H\"", "Somebody wrote under it in small letters: \"(Unless you knock first.)\"" });
                }
                else
                {
                    talk.say({ "A crooked old sign:", "\"PRIVATE WOODS. KEEP OUT! -H\"" });
                }
                break;
            case world_info::PROP_CB_SIGN: talk.say({ "CONRAD'S CABIN", "\"Critters welcome. People... knock first.\"" }); break;
            case world_info::PROP_CB_CABIN:
                if(ty == 327 && (tx == 23 || tx == 24))
                {
                    if(conrad)
                    {
                        talk.say({ "Knock knock! ...Old Conrad is out on the porch. He waves at you." });
                    }
                    else
                    {
                        talk.say({ "Knock knock!", "Nobody answers. A grumpy voice says: \"I'm on the PORCH, kid.\"" });
                    }
                }
                else
                {
                    talk.say({ "A cozy log cabin. Warm light glows in the windows, and the chimney puffs a little smoke." });
                }
                break;
            case world_info::PROP_CB_WOOD: talk.say({ "A big woodpile, stacked neat as a pin. Conrad must chop wood every day." }); break;
            case world_info::PROP_CB_ROCKER: talk.say({ "A rocking chair with a red plaid blanket. It creaks a little in the breeze." }); break;
            case world_info::PROP_CB_LPOST: talk.say({ "A lantern on a tall post. It lights up Conrad's whole yard." }); break;
            case world_info::PROP_CB_FEEDER: talk.say({ "A bird feeder full of seeds. A cardinal and a blue jay are sharing a snack." }); break;
            case world_info::PROP_CB_LOGFEEDER: talk.say({ "A hollow log full of acorns and seeds. Conrad leaves snacks out for the critters!" }); break;
            case world_info::PROP_CB_BASIN: talk.say({ "A stone bowl of fresh water for the critters. A Peepling is taking a bath!" }); break;
            case world_info::PROP_CB_FIREPIT: talk.say({ "A little fire crackles in a ring of stones. It's warm and cozy." }); break;
            case world_info::PROP_CB_LOGSEAT: talk.say({ "A log to sit on by the fire. You sit for a second... Ahh." }); break;
            case world_info::PROP_CB_BARREL: talk.say({ "A rain barrel full of water for the garden." }); break;
            case world_info::PROP_CB_STUMP: talk.say({ "A chopping stump with a split log on it." }); break;
            case world_info::PROP_CB_BARROW: talk.say({ "A wheelbarrow full of pumpkins from the garden!" }); break;
            case world_info::PROP_CB_GARDEN: talk.say({ "Conrad's garden: pumpkins, cabbages, carrots and beans.", "A little Banditail is eyeing the carrots..." }); break;
            case world_info::PROP_CB_ROCK: talk.say({ "A mossy old rock. Something small is hiding under it." }); break;
            default: break;
            }
        }
        else if(prop >= world_info::PROP_SC_SIGN)
        {
            // soccerProp
            if(gear_gone(tx, ty))
            {
                return;
            }

            bool remy = trainers::boss_beaten("remy");

            switch(prop)
            {
            case world_info::PROP_SC_SIGN: talk.say({ "SOCCER FIELD", "Home of the Fawn Kickers. Please pick up your water bottles!" }); break;
            case world_info::PROP_SC_GOAL_N: talk.say({ "A soccer goal with a big white net.", "Goalie Kip guards this one. Nothing gets past him!" }); break;
            case world_info::PROP_SC_GOAL_S:
                talk.say({ remy ? "A soccer goal. Remy has scored about a million goals in this net." : "A soccer goal. There are Critter Treat crumbs stuck in the net!" });
                break;
            case world_info::PROP_SC_JACKET: talk.say({ "Somebody forgot a red jacket on the bleachers." }); break;
            case world_info::PROP_SC_BLEACHERS: talk.say({ "The bleachers. On game days they're full of cheering parents!" }); break;
            case world_info::PROP_SC_SCORE: talk.say({ "The scoreboard. HOME 3, AWAY 2. Somebody forgot to turn it off!" }); break;
            case world_info::PROP_SC_BENCH: talk.say({ "The team bench. There's a water bottle for every player." }); break;
            case world_info::PROP_SC_COOLER: talk.say({ "A big orange water cooler. You take a cup. Ahh, cold!" }); break;
            case world_info::PROP_SC_CONE: talk.say({ "An orange cone for dribbling drills. Weave in, weave out!" }); break;
            case world_info::PROP_SC_BALLBAG:
                if(game.cleanup_open && ! remy)
                {
                    int got = __builtin_popcount(game.cleanup);

                    if(got >= world_info::GEAR_COUNT)
                    {
                        talk.say({ "A mesh bag full of soccer balls. Every ball is back. Nice!" });
                    }
                    else
                    {
                        bn::string<96> line("A mesh bag for the soccer balls. Fletcher has picked up ");
                        line.append(bn::to_string<4>(got));
                        line.append(" of ");
                        line.append(bn::to_string<4>(world_info::GEAR_COUNT));
                        line.append(" balls and cones.");
                        talk.say({ line });
                    }
                }
                else
                {
                    talk.say({ "A mesh bag full of soccer balls. One is missing. A critter probably took it!" });
                }
                break;
            case world_info::PROP_SC_BALL: talk.say({ "A soccer ball. You give it a little tap. Boop!" }); break;
            case world_info::PROP_SC_FLAG: talk.say({ "A corner flag. It flaps in the breeze." }); break;
            default: break;
            }
        }
        else if(prop >= world_info::PROP_PG_SIGN)
        {
            // playgroundProp
            switch(prop)
            {
            case world_info::PROP_PG_SIGN:
                talk.say({ "PLAYGROUND", "A fort, a slide, a tube, swings, a climbing dome, sandboxes and picnic tables. Play nice and have fun!" });
                break;
            case world_info::PROP_PG_FORT: talk.say({ "A wooden play fort with a red roof! You can see the whole playground from the top." }); break;
            case world_info::PROP_PG_DOME: talk.say({ "A climbing dome made of bright bars. Up, up, up!" }); break;
            case world_info::PROP_PG_SEESAW: talk.say({ "A seesaw. It's no fun all by yourself." }); break;
            case world_info::PROP_PG_BUG: talk.say({ "A ladybug on a big spring. Boing, boing!" }); break;
            case world_info::PROP_PG_FROG: talk.say({ "A frog on a big spring. Ribbit, boing!" }); break;
            case world_info::PROP_PG_MERRY: talk.say({ "A merry-go-round. Spin it fast and the whole world goes round and round!" }); break;
            case world_info::PROP_PG_SHELTER: talk.say({ "The picnic shelter. It keeps the tables dry when it rains." }); break;
            case world_info::PROP_PG_FOUNTAIN: talk.say({ "A drinking fountain. You take a big gulp. Ahh, cold!" }); break;
            case world_info::PROP_PG_TRASH: talk.say({ "A trash can. Somebody threw away a whole sandwich! A squirrel is eyeing it." }); break;
            case world_info::PROP_PG_TABLE:
                talk.say({ game.clark_drop && tx >= 63 && tx <= 64 && ty == 38 ? "Lena's drawings! A butterfly, a bee and a mantis. So colorful!"
                                                                               : "A picnic table. Somebody spilled juice on it. Sticky!" });
                break;
            case world_info::PROP_PG_SAND: talk.say({ "The sandbox. Somebody built a little sand castle and left a red pail." }); break;
            case world_info::PROP_PG_SWINGS: talk.say({ "The swings creak in the breeze. Wheee!" }); break;
            case world_info::PROP_PG_SLIDE: talk.say({ "A tall yellow slide. It looks super fast!" }); break;
            case world_info::PROP_PG_TUBE: talk.say({ "A green crawl tube. It echoes when you talk. Hello-o-o!" }); break;
            default: break;
            }
        }
        else if(prop >= world_info::PROP_CAR)
        {
            if(tx >= 195 && tx <= 196 && ty >= 19 && ty <= 20 && bn::string_view(world_info::CARS[prop - world_info::PROP_CAR].color) == "red")
            {
                talk.say({ "Remy's mom's red SUV. There's a box of orange slices on the seat for halftime." });
                return;
            }

            const world_info::car_info& car = world_info::CARS[prop - world_info::PROP_CAR];
            bn::string<96> line("A shiny ");
            line.append(car.color);
            line.append(car.suv ? " SUV" : " car");
            line.append(". Better not leave fingerprints on it!");
            talk.say({ line });
        }
    }

    // What A shows when Fletcher faces something indoors (Room.examine: the room's own text, else EXAMINE).
    void examine_room(dialog& talk, const room_view& room, int tx, int ty)
    {
        int kind = room.kind_at(tx, ty);

        if(! kind)
        {
            return;
        }

#if PLAYTEST_CANDY_STASH
        // playtesting only (take out for the final build): the guitar amp at home hides a stash of
        // Level Candies, topped back up to 99 each time it's checked
        if(kind == 1 && (room.index() == room_info::HOME1 || room.index() == room_info::HOME2) &&
           game.bag[mon_data::IT_LEVEL_CANDY] < 99)
        {
            game.bag[mon_data::IT_LEVEL_CANDY] = 99;
            talk.say({ "Something's stuffed behind the guitar amp...", "Fletcher found a stash of LEVEL CANDIES! (99 in the bag)" });
            return;
        }
#endif

        for(const room_info::room_text& t : room_info::ROOM_EXAMINE)
        {
            if(t.room == room.index() && t.kind == kind)
            {
                talk.say(t.lines.lines, t.lines.count);
                return;
            }
        }

        const room_info::text& t = room_info::EXAMINE[kind];

        if(t.count)
        {
            talk.say(t.lines, t.count);
        }
    }

    int door_room(int tx, int ty)
    {
        for(const room_info::door& d : room_info::DOORS)
        {
            if(d.x == tx && d.y == ty)
            {
                return d.room;
            }
        }

        return -1;
    }

    constexpr int FADE_FRAMES = 12;
    constexpr int EAGLE_X = 226, EAGLE_Y = 309;   // LIBERTALON: where the pier meets the shore

    // the street at a map tile (the map's street_grid): 1 + its index, or 0
    int street_at(int tx, int ty)
    {
        if(tx < 0 || ty < 0 || tx >= world_info::WIDTH || ty >= world_info::HEIGHT)
        {
            return 0;
        }

        return world_street_bin[ty * world_info::WIDTH + tx];
    }

    // zones.js SOUND_HINTS: after the mini-boss, a sound on the street sign gets louder near the boss
    struct sound_hint
    {
        int zone;
        const char* after;     // the mini-boss (nullptr: from the start)
        const char* boss;
        int fx;
        int bands[5];          // tiles away or less
        const char* lines[5];  // what you hear
    };

    constexpr sound_hint SOUND_HINTS[] = {
        { 2, "rhett", "desmond", sound::fx::SFX_STATIC, { 6, 16, 32, 60, 999 },
          { "KSSSHHT!! Super loud static! Desmond is right here!", "Kssht! Kssht! The static is really loud now!",
            "Kssht... kssht... The static is getting louder.", "kssh... Some faint static.",
            "...A tiny crackle of static, far away." } },
        { 3, "toby", "bobby", sound::fx::SFX_THUNK, { 6, 16, 32, 60, 999 },
          { "THUNK! THUNK! The ball is smacking the fence right here!", "Thunk! Thunk! It's really loud now. Bobby must be close!",
            "Thunk... thunk... The sound is getting louder.", "thunk... A ball hitting a fence, somewhere.",
            "...A tiny thunk, far away." } },
        { 7, nullptr, "conrad", sound::fx::SFX_HOOT, { 10, 22, 38, 60, 999 },
          { "WHOOO! WHOOO! The owl is right over your head! The cabin must be here!", "Hoo-hoo! Hoo-hoo! A big owl, really close now.",
            "Hoo... hoo... An owl. It sounds closer.", "hoo... An owl, somewhere deep in the woods.",
            "...A tiny hoot, far, far away." } },
        { 8, nullptr, "thornton", sound::fx::SFX_BEEP, { 9, 20, 36, 60, 999 },
          { "BEEP BEEP!! A shiny red car is honking right here!", "Beep beep! Beep beep! A car alarm, really close now.",
            "beep beep... A car alarm. It's getting louder.", "...beep... A car beeping, somewhere on the loop.",
            "...A tiny beep, far, far away." } },
    };
    // Fawn Pond Park's birdhouse stations (map Points type "birdhouse": station number = bit + 1)
    constexpr int BIRDHOUSES[5][2] = { { 209, 235 }, { 197, 211 }, { 221, 151 }, { 197, 115 }, { 221, 127 } };
    constexpr const char* BIRD_FACTS[5] = {
        "Birdhouse Station 1. Baltimore orioles weave a hanging nest that looks like a little sock!",
        "Birdhouse Station 2. Bluebirds love boxes like this one. They eat bugs, not birdseed.",
        "Birdhouse Station 3. A cardinal stays red all winter. The girl cardinals are brown with a red beak.",
        "Birdhouse Station 4. Chickadees hide seeds all over the park and remember where they put them.",
        "Birdhouse Station 5. Woodpeckers drum on trees to say hello. Rat-a-tat-tat!",
    };
    // until Miss Greta is beaten, each new station has a note that leads to her
    constexpr const char* BIRD_NOTES[4] = {
        "A note is pinned to the post: \"Five birdhouses, five bird friends. Visit them all!\"",
        "A note is pinned to the post: \"The birds have been jumpy. Somebody keeps scaring them.\"",
        "A note is pinned to the post: \"The fishing lady feeds the birds by the pier.\"",
        "A note is pinned to the post: \"One more birdhouse! Then go see the fishing lady.\"",
    };
    constexpr int BIRD_EAR = 13;   // tiles: how far the chirps carry

    constexpr bn::fixed HINT_VOL[5] = { 1, bn::fixed(0.65), bn::fixed(0.4), bn::fixed(0.2), bn::fixed(0.08) };

    // a clue lying on the ground at the tile (engine.js clueAt), or -1
    int clue_at(int tx, int ty)
    {
        for(int i = 0; i < trainer_data::CLUE_COUNT; ++i)
        {
            const trainer_data::clue& c = trainer_data::CLUES[i];

            if(c.x >= 0 && c.x == tx && c.y == ty && c.zone <= game.zone && ! (game.clues & (1u << i)))
            {
                return i;
            }
        }

        return -1;
    }

    // engine.js itemAt: a prize not picked up yet at this tile, out in the open (hidden false: a pouch on the ground)
    // or tucked into a mailbox, car, bush or bench (hidden true). -1 if none.
    int item_at(int tx, int ty, bool hidden)
    {
        for(int i = 0; i < item_points::COUNT; ++i)
        {
            const item_points::point& p = item_points::POINTS[i];

            if(p.x == tx && p.y == ty && (p.where != item_points::OPEN) == hidden && ! (game.found & (uint64_t(1) << i)))
            {
                return i;
            }
        }

        return -1;
    }

    // the twinkle where a clue lies (engine.js "glint": it shrinks to 0.6 and back every 1.3 s), and the little
    // pouches of the prizes out in the open (setupItems: they bob 1.5 px up and back every 1.4 s)
    class clue_glints
    {

    public:
        void draw(int left, int top)
        {
            draw_pouches(left, top);

            int k = int(game.play_frames % 78);
            k = k < 39 ? k : 78 - k;
            bn::fixed u = bn::fixed(k) / 39;
            bn::fixed scale = 1 - bn::fixed(0.4) * u * u * (3 - 2 * u);   // Sine.easeInOut, near enough

            for(int i = 0; i < trainer_data::CLUE_COUNT; ++i)
            {
                const trainer_data::clue& c = trainer_data::CLUES[i];
                int x = left + c.x * TILE + 8 - 120, y = top + c.y * TILE + 9 - 80;
                bool show = clue_at(c.x, c.y) == i && x > -136 && x < 136 && y > -96 && y < 96;

                if(! show)
                {
                    _sprites[i].reset();
                    continue;
                }

                if(! _sprites[i])
                {
                    _sprites[i] = bn::sprite_items::glint.create_sprite_optional(0, 0);

                    if(! _sprites[i])
                    {
                        continue;   // no room for the sparkle right now
                    }
                }

                _sprites[i]->set_position(x, y);
                _sprites[i]->set_scale(scale);
                _sprites[i]->set_z_order(walker_z(top + c.y * TILE) - 3);
            }
        }

    private:
        bn::optional<bn::sprite_ptr> _sprites[trainer_data::CLUE_COUNT];
        bn::optional<bn::sprite_ptr> _pouches[item_points::COUNT];

        void draw_pouches(int left, int top)
        {
            int k = int(game.play_frames % 84);
            k = k < 42 ? k : 84 - k;
            int bob = k >= 21 ? 1 : 0;   // up 1.5 px and back (Sine.easeInOut), in whole pixels

            for(int i = 0; i < item_points::COUNT; ++i)
            {
                const item_points::point& p = item_points::POINTS[i];
                int x = left + p.x * TILE + 8 - 120, y = top + p.y * TILE + 10 - 80 - bob;
                bool show = p.where == item_points::OPEN && ! (game.found & (uint64_t(1) << i)) &&
                            x > -136 && x < 136 && y > -96 && y < 96;

                if(! show)
                {
                    _pouches[i].reset();
                    continue;
                }

                if(! _pouches[i])
                {
                    _pouches[i] = bn::sprite_items::pouch.create_sprite_optional(0, 0);

                    if(! _pouches[i])
                    {
                        continue;   // no room for it right now
                    }
                }

                _pouches[i]->set_position(x, y);
                _pouches[i]->set_z_order(walker_z(top + p.y * TILE) - 2);
            }
        }
    };

    // engine.js shadeTint and the night shade: the wash's color for the hour, as a fade (color, intensity) that
    // takes white to the wash's color the way a multiply does (black comes out a little blue)
    void outdoor_wash(bn::color& color, bn::fixed& intensity)
    {
        int k = bn::min(1000, darkness_permille() * 1000 / 550);

        if(k <= 0)
        {
            color = bn::color();
            intensity = 0;
            return;
        }

        constexpr int DUSK[3] = { 244, 196, 160 }, NIGHT[3] = { 42, 52, 112 };
        int t[3];

        for(int c = 0; c < 3; ++c)
        {
            t[c] = k < 500 ? 255 + (DUSK[c] - 255) * k / 500 : DUSK[c] + (NIGHT[c] - DUSK[c]) * (k - 500) / 500;
        }

        int low = bn::min(t[0], bn::min(t[1], t[2]));
        int i = 255 - low;   // out of 255
        int f[3];

        for(int c = 0; c < 3; ++c)
        {
            f[c] = i ? (t[c] - low) * 31 / i : 0;
        }

        color = bn::color(f[0], f[1], f[2]);
        intensity = bn::fixed(i) / 255;
    }

    void set_fade(int step)
    {
        bn::fixed k = bn::fixed(step) / FADE_FRAMES;
        bn::bg_palettes::set_fade(bn::color(0, 0, 0), k);
        bn::sprite_palettes::set_fade(bn::color(0, 0, 0), k);
    }

#ifdef AUTOTOUR
    // Stress test (build with USERFLAGS=-DAUTOTOUR): run a lawnmower pattern across the map ignoring walls,
    // and stop with an error screen if the streamed map ever disagrees with the ROM data or a frame is missed.
    struct tour_leg
    {
        int dir, tiles;
    };

    constexpr tour_leg TOUR[] = { { RIGHT, 60 }, { DOWN, 6 }, { LEFT, 60 }, { DOWN, 6 } };
#endif
}

namespace
{
    // the family at home (story.js ROOM_NPCS.home1): ids 0 mom, 1 dad, 2 delaney
    enum { MOM = 0, DAD = 1, DELANEY = 2 };
    constexpr int RES_BASE = 100;   // a neighbor at home (residents.js): RES_BASE + their resident_data::RESIDENTS index

    const bn::sprite_item& person_item(int id)
    {
        if(id >= RES_BASE)
        {
            return resident_data::walk_item(resident_data::RESIDENTS[id - RES_BASE].look);
        }

        return id == MOM ? bn::sprite_items::mom : id == DAD ? bn::sprite_items::dad : bn::sprite_items::delaney;
    }

    // engine.js WANDER: wait 1.8-4.2 s, then a 40% chance to step forward, else turn 90 degrees; 320 ms a step
    constexpr int WANDER_MIN = 108, WANDER_MAX = 252, WANDER_STEP_FRAMES = 19;
    constexpr int LEAVE_STEP_FRAMES = 11;      // Delaney hurrying out (190 ms a step)

    struct house
    {
        bn::vector<person, 3> people;
        bn::vector<house_pet, 3> pets;

        void clear()
        {
            people.clear();
            pets.clear();
        }

        person* person_at(int x, int y)
        {
            for(person& n : people)
            {
                if(n.tx == x && n.ty == y)
                {
                    return &n;
                }
            }

            return nullptr;
        }

        person* find(int id)
        {
            for(person& n : people)
            {
                if(n.id == id)
                {
                    return &n;
                }
            }

            return nullptr;
        }

        house_pet* pet_at(int x, int y)
        {
            for(house_pet& a : pets)
            {
                if(a.tx == x && a.ty == y)
                {
                    return &a;
                }
            }

            return nullptr;
        }

        void remove_pet(int species)
        {
            for(int i = 0; i < pets.size(); ++i)
            {
                if(pets[i].species == species)
                {
                    pets.erase(pets.begin() + i);
                    return;
                }
            }
        }

        void remove_person(int id)
        {
            for(int i = 0; i < people.size(); ++i)
            {
                if(people[i].id == id)
                {
                    people.erase(people.begin() + i);
                    return;
                }
            }
        }

        [[nodiscard]] bool occupied(int x, int y)
        {
            return person_at(x, y) || pet_at(x, y);
        }
    };
}

int main()
{
    bn::core::init();
    new_game();
    save::init();
    bn::bg_palettes::set_transparent_color(bn::color(0, 0, 0));   // around rooms smaller than the screen

    // The scene's big pieces live in EWRAM: the stack (in IWRAM) has to hold main's frame plus a whole battle.
    struct scene_parts
    {
        bn::optional<world_map> world;
        bn::optional<room_view> room;
        bn::optional<tall_grass> grass;
        bn::optional<clue_glints> glints;
        bn::optional<night_lights> lights;
        // Delaney outdoors: waiting out front of the house for a battle (delaneySpot), or at the park exit (DEL_EXIT)
        bn::optional<person> del_out;
        // Ray the guitar player (zones.js spawnRay), just inside the park gate once Zone 4 is open
        bn::optional<bn::sprite_ptr> ray_sprite;
        bn::vector<bn::sprite_ptr, 4> gate_sprites;   // Mr. Thornton's gates, keypad and package
        bn::optional<bn::sprite_ptr> zap_sprite;      // a spark on Mr. Thornton's car (until he's beaten)
        bn::optional<bn::sprite_ptr> eagle_sprite;    // Libertalon by the pier (after the game, in the morning)
        bn::optional<bn::sprite_ptr> family_car;      // Mom's SUV, parked in front of the garage (setupParkedCar)
        bn::vector<person, 2> visitors;   // in a scene for a moment (Elodie and Lena hopping out of Clark's car)
        sign_banner banner;
        bn::optional<follower> partner;
        house home;
        dialog talk;
        script story;
    };

    alignas(scene_parts) static BN_DATA_EWRAM_BSS uint8_t parts_storage[sizeof(scene_parts)];
    scene_parts& parts = *new(parts_storage) scene_parts();
    auto& world = parts.world;
    auto& room = parts.room;
    set_room_tops(&room);   // walkers indoors go behind or in front of the furniture (people.h)
    auto& grass = parts.grass;
    auto& glints = parts.glints;
    auto& lights = parts.lights;
    auto& del_out = parts.del_out;
    auto& ray_sprite = parts.ray_sprite;
    auto& gate_sprites = parts.gate_sprites;
    auto& eagle_sprite = parts.eagle_sprite;
    auto& family_car = parts.family_car;
    auto& zap_sprite = parts.zap_sprite;
    int zap_clock = 0, zap_x = 0, zap_y = 0;
    auto& visitors = parts.visitors;
    auto& banner = parts.banner;
    auto& partner = parts.partner;
    auto& home = parts.home;
    auto& talk = parts.talk;
    auto& story = parts.story;
    int del_x = 157, del_y = 292, del_facing = DOWN;
    bool del_exit = false;       // she's at the park exit (rival battle 3)
    bool finale_lost = false;    // lost the back-yard battle: Mom says Delaney is waiting out there (finaleLost)
    bool del_exit_due = false;   // Fletcher was just moved there: her lines and the battle
    bool lap_card_due = false;   // Iona was just beaten: her LAP CARD once the screen is back
    bool ike_digit_due = false;  // Ike was just beaten: the last number of the gate code
    // ray_listen: Fletcher is listening to Ray's song (rayListen), and the first time through the whole thing he
    // gets the ENCORE CHARM
    constexpr int RAY_X = 224, RAY_Y = 106;
    bool ray_listen = false, ray_gift = false;
    // the family car in the driveway (HOME_DRIVE.garage: parked nose in, in front of the garage), unless Mom's out in it
    constexpr int PARK_X = 152, PARK_Y = 289;
    bool car_out = false;
    bool ride_drop = false;   // coming home in Mom's car: she pulls into the driveway (rideDropOff)
    auto parked_at = [&](int x, int y)
    {
        return world && ! car_out && x >= PARK_X && x <= PARK_X + 1 && y >= PARK_Y && y <= PARK_Y + 1;
    };

    auto ray_here = [&](int x, int y)
    {
        return world && game.zone >= 4 && x == RAY_X && y == RAY_Y;
    };
    int last_street = 0;              // engine.js lastStreet: the sign shows when he walks onto another street
    int hint_band = -1, hint_steps = 0;
    bn::random rng;

    // the house Fletcher is in walks out of this door (the web game's data.door)
    int door_x = world_info::SPAWN_TX, door_y = world_info::SPAWN_TY - 1;
    for(const room_info::door& d : room_info::DOORS)
    {
        if(d.room == room_info::HOME1)
        {
            door_x = d.x;
            door_y = d.y;
        }
    }

    const int home_door_x = door_x, home_door_y = door_y;
    int tx, ty, facing;
    trainers::reset();
#if defined(START_TX) && defined(START_TY)
    tx = START_TX;      // test builds: USERFLAGS="-DSTART_TX=.. -DSTART_TY=.." start outdoors, with Pepper
    ty = START_TY;
#ifdef START_FACING
    facing = START_FACING;
#else
    facing = DOWN;
#endif
#ifdef START_CLOCK
    game.clock = START_CLOCK;
#endif
#ifdef TEST_HAS_BIKE
    game.bag[mon_data::IT_BIKE] = 1;
#endif
#ifdef TEST_NINA_BEATEN
    game.trainer_day[trainer_data::ROUTE_COUNT] = 1;
#endif
#ifdef TEST_BOSSES_BEATEN
    for(int i = 0; i < TEST_BOSSES_BEATEN; ++i)
    {
        game.trainer_day[trainer_data::ROUTE_COUNT + i] = 1;   // the first bosses, in zones.js order
    }
#endif
#ifdef START_ZONE
    game.zone = START_ZONE;
#endif
#ifdef TEST_CLARK_DROP
    game.clark_drop = true;   // the girls are already at the playground
#endif
#ifdef TEST_ELODIE_SPOT
    game.elodie_spot = TEST_ELODIE_SPOT;   // 0 swings, 1 slide, 2 tube
#endif
#ifdef TEST_CLEANUP
    game.cleanup_open = true;
    game.cleanup = TEST_CLEANUP;   // a bit for each ball or cone already picked up
#endif
#ifdef TEST_LANTERNS
    game.lanterns = TEST_LANTERNS;   // a bit for each of Conrad's lanterns already lit
#endif
#ifdef TEST_THORN_CODE
    game.thorn_code = TEST_THORN_CODE;   // the numbers of the gate code Fletcher knows
#endif
#ifdef TEST_THORN_GATE
    game.thorn_gate = true;
#endif
#ifdef TEST_DEL_EXIT
    game.del3 = 1;   // test builds: Delaney waiting at the park exit (START_TX=222 START_TY=111)
    del_exit = true;
    del_x = 222;
    del_y = 108;
    del_facing = DOWN;
    del_exit_due = true;
#endif
#ifdef TEST_DEL_FIELD
    game.del3 = 2;   // test builds: Delaney waiting at the soccer field gate (START_TX=203 START_TY=24)
    game.del4 = 1;
    del_exit = true;
    del_x = 200;
    del_y = 24;
    del_facing = RIGHT;
    del_exit_due = true;
#endif
#ifdef TEST_DEL_WOODS
    game.del5 = 1;   // test builds: Delaney waiting at the edge of the Dark Forest (START_TX=77 START_TY=332)
    del_exit = true;
    del_x = 79;
    del_y = 332;
    del_facing = LEFT;
    del_exit_due = true;
#endif
#ifdef TEST_DEL_WAITING
    game.del_first = game.del_challenge = game.del_waiting = true;   // Delaney out front, waiting to battle
#endif
#ifdef TEST_GAME_DONE
    game.finale = 3;   // after the credits: the postgame
    game.game_done = true;
    game.mom_thanks = true;
#endif
#ifdef TEST_EAGLE_CLUES
    game.eagle_clues = TEST_EAGLE_CLUES;   // a bit for each badge boss already rematched (EAGLE_BOSSES order)
#endif
#ifdef TEST_FINALE
    game.finale = 1;   // Delaney called: she's waiting in the back yard
#endif
#ifdef TEST_BIRDHOUSES
    game.birdhouses = TEST_BIRDHOUSES;   // a bit for each station already checked
#endif
    world.emplace();
    dress_world(*world);
    grass.emplace();
    glints.emplace();
    lights.emplace();
    game.dad_waved = game.dad_intro = game.rival_picked = game.nets = game.z1_start = game.watch = true;
    game.partner = PEPPER;
    game.rival = CINDER;
    game.party.push_back(make_critter(PEPPER, START_LEVEL));
#ifdef START_XP_NEAR
    game.party[0].xp = xp_for(START_LEVEL + 1) - 1;   // the next win levels up
#endif
    game.bag[mon_data::IT_NET] = 5;
#ifdef TEST_BOX
    // a few critters already in the CRITTER BOX, a second one on the team, and money for the mart
    game.party.push_back(make_critter(CINDER, 8));
    game.box.push_back(make_critter(PEPPER, 5));
    game.box.push_back(make_critter(CINDER, 6));
    game.money = 1234;
#endif
#ifdef TEST_EXTRA
    game.party.push_back(make_critter(TEST_EXTRA, 7));   // one more critter on the team (for a trade)
#endif
#ifdef TEST_BIKE
    game.bag[mon_data::IT_BIKE] = 1;   // test builds: start out riding
    game.biking = true;
#endif
#ifdef TEST_ALL_ITEMS
    for(int i = 0; i < mon_data::ITEMS; ++i)
    {
        game.bag[i] = 1;   // test builds: one of everything, to see each description in the bag
    }
#endif
#ifdef TEST_CANDY
    game.bag[mon_data::IT_MEGA_CANDY] = 2;   // test builds: candy to feed from the bag
#endif
#ifdef TEST_FULL_TEAM
    // six on the team, of different kinds (sprite memory in the TEAM page)
    for(int sp : { 4, 10, 15, 22, 30 })
    {
        if(game.party.size() < 6)
        {
            game.party.push_back(make_critter(sp, 9));
        }
    }
#endif
#ifdef START_ROOM
    // test builds: start inside a room (START_TX/TY are the room's tiles)
    lights.reset();
    glints.reset();
    grass.reset();
    world.reset();
    room.emplace(START_ROOM);
#ifdef START_DOOR_X
    door_x = START_DOOR_X;   // the door outside (a neighbor's house: who lives there)
    door_y = START_DOOR_Y;
#endif
#endif
    partner.emplace(game.partner, tx, ty, facing, true);
#elif defined(AUTOTOUR)
    tx = 20;
    ty = 60;
    facing = DOWN;
    world.emplace();
    dress_world(*world);
    grass.emplace();
    glints.emplace();
    lights.emplace();
#else
    // the title screen: a saved game, or a new game upstairs in Fletcher's room (the web game's NEW_GAME)
    save::place start;
    bool fresh = true;
#if ! defined(TEST_INPUT) || defined(TEST_OPENING)
    run_boot();   // the boot-up opening and PRESS START, before the title's menu
#endif
#if ! defined(TEST_INPUT) || defined(TEST_TITLE)
    fresh = run_title(start);

    if(fresh)
    {
        run_intro(talk);   // Dad's welcome, before Fletcher wakes up
    }
#elif defined(TEST_INTRO)
    run_intro(talk);
#endif

    if(fresh)
    {
        tx = 2;
        ty = 7;
        facing = DOWN;
        room.emplace(room_info::HOME2);
    }
    else
    {
        tx = start.x;
        ty = start.y;
        facing = start.facing & 3;
        constexpr int ROOM_COUNT = int(sizeof(room_info::ROOMS) / sizeof(room_info::ROOMS[0]));

        if(start.room >= ROOM_COUNT || (start.room < 0 && (tx < 0 || ty < 0 || tx >= world_info::WIDTH || ty >= world_info::HEIGHT)))
        {
            // a save from a build whose rooms or map have changed: back home by the door
            start.room = room_info::HOME1;
            start.door_x = -1;
            tx = room_info::ROOMS[room_info::HOME1].mat_x;
            ty = room_info::ROOMS[room_info::HOME1].mat_y - 1;
        }

        if(start.room >= 0)
        {
            room.emplace(start.room);

            if(start.door_x >= 0)
            {
                door_x = start.door_x;   // the house's own door (a save from before version 14 goes out the front door)
                door_y = start.door_y;
            }
        }
        else
        {
            world.emplace();
            dress_world(*world);
            grass.emplace();
            glints.emplace();
            lights.emplace();
        }

        // a saved tile that's solid now (the map was re-exported): the nearest open tile
        auto open_at = [&](int x, int y)
        {
            return room ? ! room->blocked(x, y, -1) : ! world->blocked(x, y);
        };

        if(! open_at(tx, ty))
        {
            bool found = false;

            for(int r = 1; r <= 12 && ! found; ++r)
            {
                for(int dy = -r; dy <= r && ! found; ++dy)
                {
                    for(int dx = -r; dx <= r && ! found; ++dx)
                    {
                        if((dx == -r || dx == r || dy == -r || dy == r) && open_at(tx + dx, ty + dy))
                        {
                            tx += dx;
                            ty += dy;
                            found = true;
                        }
                    }
                }
            }
        }

        if(game.partner >= 0)
        {
            partner.emplace(game.partner, tx, ty, facing, true);
        }
    }
#endif
    int from_x = tx * TILE, from_y = ty * TILE;
    int px = from_x, py = from_y;         // pixel position of the tile's top-left corner (world or room pixels)
    int step_frame = 0, step_frames = 0;  // progress through the current step; 0 frames = standing
    bool hopping = false;                   // this step is a hop down over a ledge (engine.js hop)
    int hop_lift = 0;                       // how high he is mid-hop, in pixels
    int cam_dx = 0, cam_dy = 0;             // the camera looks this far from him (a cutscene pans it away)
    int tap_hold = 0;                       // frames a new way has been held from standing (a tap turns in place)
    int step_ended_at = -100;               // play_frames when the last step ended (walking on doesn't wait)
    int anim_clock = 0, anim_step = 0;

    bn::sprite_ptr player = bn::sprite_items::fletcher.create_sprite(0, 0);
    const bn::sprite_item* player_sheet = &bn::sprite_items::fletcher;

    // where to go once the screen has faded out (-1: nowhere; -2: outdoors)
    int go_room = -1, go_x = 0, go_y = 0, go_facing = DOWN;
    int fade_step = 0;    // > 0 while fading out, < 0 while fading in
    int bump_at = -100;   // when he last bumped into something (play frames)
    bool save_due = false;   // autosave once he's standing still with nothing going on (the web game saves every step)
#if ! defined(START_TX) && ! defined(AUTOTOUR) && (! defined(TEST_INPUT) || defined(TEST_TITLE) || defined(TEST_INTRO))
    fade_step = -FADE_FRAMES;   // in from the title's black
#endif
    bool delaney_leaving = false;
    int turn_back = -1;   // Dad said that's too far: walk back this way once he's done talking
    int boss_won = -1;    // a boss with a badge was just beaten (bossWon is due)

    // Room.create for the people in it
    auto enter_room = [&](int r)
    {
        home.clear();

        if(r == room_info::HOME2 && game.morning_after)
        {
            game.morning_after = false;
            story.say({ "The next morning...", "The critters are calm. The whole neighborhood is peaceful again." });
            story.speaker(faces::FLETCHER);   // (fletcher:happy)
            story.say({ "Delaney is out in the front yard. She looks so happy!" });
            story.speaker(-1);
            story.say({ "You saved the neighborhood! Keep exploring and fill your Field Guide." });
            story.speaker(faces::FLETCHER);   // (fletcher:thinking)
            story.say({ "I bet my old rivals want rematches. Jonas, Desmond, Miss Greta... all of them!" });
            story.speaker(-1);
        }

        if(r != room_info::HOME1 && r != room_info::HOME2)
        {
            int ri = resident_data::at_door(door_x, door_y);

            if(ri >= 0)
            {
                const resident_data::resident& who = resident_data::RESIDENTS[ri];
                home.people.push_back(person(RES_BASE + ri, person_item(RES_BASE + ri), who.spot_x, who.spot_y, who.spot_facing,
                                             who.wander));
                home.people.back().wait = WANDER_MIN + rng.get_int(WANDER_MAX - WANDER_MIN);
            }
        }

        if(r == room_info::HOME1)
        {
            home.people.push_back(person(MOM, person_item(MOM), 3, 4, UP, true));
            home.people.push_back(person(DAD, person_item(DAD), 11, 5, LEFT, true));

            if(! game.rival_picked)
            {
                home.people.push_back(person(DELANEY, person_item(DELANEY), 8, 4, DOWN, false));
            }

            // Pepper by his bed, Flint by the stove, Cinder watching the fish
            constexpr int PET_SPOT[3][2] = { { 13, 8 }, { 4, 3 }, { 11, 3 } };

            for(int sp = 0; sp < 3; ++sp)
            {
                if(sp != game.partner && sp != game.rival)
                {
                    home.pets.push_back(house_pet(sp, PET_SPOT[sp][0], PET_SPOT[sp][1]));
                }
            }

            for(person& n : home.people)
            {
                n.wait = WANDER_MIN + rng.get_int(WANDER_MAX - WANDER_MIN);
            }

            if(! game.dad_waved)
            {
                game.dad_waved = true;
                story.say({ "Fletcher! Over here, buddy!" });
            }

            if(game.whiteout)
            {
                // Mom checks on your team (Room.create: meet("mom", ["left", "right", "up"]))
                game.whiteout = false;

                for(critter& m : game.party)
                {
                    heal_critter(m);
                }

                constexpr int SIDES[3][3] = { { -1, 0, RIGHT }, { 1, 0, LEFT }, { 0, -1, DOWN } };

                for(const auto& side : SIDES)
                {
                    int mx = go_x + side[0], my = go_y + side[1];

                    if(! room->blocked(mx, my, side[2]) && ! home.occupied(mx, my))
                    {
                        home.remove_person(MOM);
                        home.people.push_back(person(MOM, person_item(MOM), mx, my, side[2], false));
                        go_facing = OPPOSITE[side[2]];
                        break;
                    }
                }

                story.act(ACT_FACE_PLAYER, MOM);
                story.speaker(faces::MOM);

                if(finale_lost)
                {
                    // lost the finale: Delaney went right back out to the back yard
                    finale_lost = false;
                    game.del_gloat = false;
                    story.say({ "Delaney came in and said you two had a battle in the back yard.",
                                "Then she went right back out there. She says she'll wait for you.",
                                "Let me fix up your team... There! Everyone's all better.",
                                "Whatever is going on, I think she really needs her big brother tonight." });
                }
                else if(game.del_gloat)
                {
                    // lost to Delaney: she beat him home
                    game.del_gloat = false;
                    story.say({ "Delaney came running in yelling that she beat you in a battle.",
                                "Oh, sweetie. Everybody loses sometimes. Even the best trainers.",
                                "Let me fix up your team... There! Everyone's all better." });
                }
                else
                {
                    story.say({ "Oh, sweetie! You look exhausted.", "Let me fix up your team... There! Everyone's all better.",
                                "Be careful out there, okay?" });
                }
                story.act(ACT_LET_WANDER, MOM);
                story.speaker(-1);
            }

            if(game.ride_home >= 0)
            {
                // rideScold
                bn::string<80> cost("That's one free ride. Don't make it a habit!");

                if(game.ride_home > 0)
                {
                    cost = "That ride cost you $";
                    cost.append(bn::to_string<8>(game.ride_home));
                    cost.append(" of your own money.");
                }

                game.ride_home = -1;
                story.speaker(faces::MOM);
                story.say({ "Fletcher! Do you know what time it is?",
                            "I was worried sick! You're old enough to watch the clock and get yourself home before dark.",
                            cost, "Next time, start heading home when the street lights come on. Okay?" });
                story.say({ "Now go upstairs and get ready for bed. Love you." });
                story.speaker(-1);
            }

            if(game.report)
            {
                zone_report(story);   // just beat a zone boss: tell Dad (playReport)
            }
        }
    };

#ifndef AUTOTOUR
    if(room)
    {
        enter_room(room->index());
    }
#endif
#if ! defined(START_TX) && ! defined(AUTOTOUR) && (! defined(TEST_INPUT) || defined(TEST_TITLE) || defined(TEST_INTRO))
    if(fresh)
    {
        // a brand-new game wakes up (startGame without a save)
        story.say({ "Good morning, Fletcher!", "Something feels different about the neighborhood today...",
                    "You hear Dad calling from downstairs." });
        story.say({ "Fletcher! Come down here, buddy! I want to show you something!" });
    }
#endif

    // npcCanGo(): free floor, off the mat and the stairs, out of everyone's way
    auto npc_can_go = [&](const person& n, int x, int y)
    {
        if((x == tx && y == ty) || (partner && partner->tx == x && partner->ty == y))
        {
            return false;
        }

        if(room->blocked(x, y, -1) || room->warp_at(x, y))
        {
            return false;
        }

        for(const person& k : home.people)
        {
            if(&k != &n && k.tx == x && k.ty == y)
            {
                return false;
            }
        }

        if(home.pet_at(x, y))
        {
            return false;
        }

        // npcKeepOff: not on or next to the mat or the stairs
        constexpr int AROUND[5][2] = { { 0, 0 }, { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };

        for(const auto& d : AROUND)
        {
            if(room->on_mat(x + d[0], y + d[1]) || room->warp_at(x + d[0], y + d[1]))
            {
                return false;
            }
        }

        return true;
    };

    // npcPath(): breadth-first search to (gx, gy) around furniture, Fletcher and his partner
    auto npc_path = [&](person& n, int gx, int gy)
    {
        const room_info::room& r = room->info();
        int8_t prev[16 * 16];
        for(int8_t& v : prev)
        {
            v = -1;
        }

        auto free = [&](int x, int y)
        {
            if(x < 0 || y < 0 || x >= r.w || y >= r.h)
            {
                return false;
            }

            if(x == gx && y == gy)
            {
                return true;
            }

            if((x == tx && y == ty) || (partner && partner->tx == x && partner->ty == y))
            {
                return false;
            }

            for(const person& k : home.people)
            {
                if(&k != &n && k.tx == x && k.ty == y)
                {
                    return false;
                }
            }

            return ! home.pet_at(x, y) && ! room->blocked(x, y, -1);
        };

        int queue[16 * 16];
        int head = 0, tail = 0;
        queue[tail++] = n.ty * 16 + n.tx;
        prev[n.ty * 16 + n.tx] = 4;

        while(head < tail)
        {
            int c = queue[head++];
            int x = c % 16, y = c / 16;

            if(x == gx && y == gy)
            {
                break;
            }

            for(int d = 0; d < 4; ++d)
            {
                int nx = x + DIR_DX[d], ny = y + DIR_DY[d];

                if(free(nx, ny) && prev[ny * 16 + nx] < 0)
                {
                    prev[ny * 16 + nx] = int8_t(d);
                    queue[tail++] = ny * 16 + nx;
                }
            }
        }

        n.path.clear();

        if(prev[gy * 16 + gx] < 0)
        {
            return false;
        }

        int dirs[64];
        int count = 0;

        for(int x = gx, y = gy; ! (x == n.tx && y == n.ty) && count < 64;)
        {
            int d = prev[y * 16 + x];
            dirs[count++] = d;
            x -= DIR_DX[d];
            y -= DIR_DY[d];
        }

        while(count && ! n.path.full())
        {
            n.path.push_back(dirs[--count]);
        }

        return true;
    };

    auto tick_people = [&]()
    {
        for(person& n : home.people)
        {
            n.update();

            if(n.moving())
            {
                continue;
            }

            if(! n.path.empty())
            {
                int d = n.path.front();
                n.path.erase(n.path.begin());
                n.step(d, LEAVE_STEP_FRAMES);
                continue;
            }

#ifdef TEST_INPUT
            if(true)   // test runs need everyone to stay put
#else
            if(! n.wander || talk.open() || story.busy())
#endif
            {
                continue;
            }

            if(--n.wait > 0)
            {
                continue;
            }

            n.wait = WANDER_MIN + rng.get_int(WANDER_MAX - WANDER_MIN);

            int to_x = n.tx + DIR_DX[n.facing], to_y = n.ty + DIR_DY[n.facing];
            bool near = true;

            if(n.id >= RES_BASE)
            {
                const resident_data::resident& who = resident_data::RESIDENTS[n.id - RES_BASE];
                near = bn::abs(to_x - who.spot_x) <= 2 && bn::abs(to_y - who.spot_y) <= 2;
            }

            if(rng.get_int(10) < 4 && near && npc_can_go(n, to_x, to_y))
            {
                n.step(n.facing, WANDER_STEP_FRAMES);
            }
            else
            {
                // TURNS: 90 degrees either way
                bool vertical = n.facing == UP || n.facing == DOWN;
                n.face(vertical ? (rng.get_int(2) ? LEFT : RIGHT) : (rng.get_int(2) ? UP : DOWN));
            }
        }

        if(delaney_leaving)
        {
            person* k = home.find(DELANEY);

            if(! k || (! k->moving() && k->path.empty()))
            {
                // out the front door
                home.remove_person(DELANEY);
                delaney_leaving = false;
                story.resume();
            }
        }
    };

    // a script action (see story.h)
    auto do_action = [&](int action, int arg)
    {
        switch(action)
        {

        case ACT_FACE_PLAYER:
            if(person* n = home.find(arg))
            {
                // toward where Fletcher stands (he may be across the room, not right in front of them)
                int ddx = tx - n->tx, ddy = ty - n->ty;
                int adx = ddx < 0 ? -ddx : ddx, ady = ddy < 0 ? -ddy : ddy;
                n->path.clear();
                n->face(! ddx && ! ddy ? OPPOSITE[facing] : adx > ady ? (ddx > 0 ? RIGHT : LEFT) : (ddy > 0 ? DOWN : UP));
            }
            break;

        case ACT_PICK_PET:
            if(talk.answer())
            {
                house_pet* pet = nullptr;

                for(house_pet& a : home.pets)
                {
                    if(a.species == arg)
                    {
                        pet = &a;
                    }
                }

                int fx = pet ? pet->tx : tx, fy = pet ? pet->ty : ty;
                game.partner = arg;
                game.party.push_back(make_critter(arg, 5));   // makeMon(species, 5)
                mark_caught(arg);
                home.remove_pet(arg);
                // it gets up right where it was sitting and turns to you
                int toward = tx > fx ? RIGHT : tx < fx ? LEFT : ty > fy ? DOWN : UP;
                partner.reset();
                partner.emplace(arg, fx, fy, toward, false);
                bn::string<48> joined(species_name(arg));
                joined.append(" joined your team!");
                story.card(arg);
                story.say({ joined });
                rival_picks(story, arg);
            }
            break;

        case ACT_HEAL:
            for(critter& m : game.party)
            {
                heal_critter(m);
            }
            break;

        case ACT_LET_WANDER:
            if(person* n = home.find(arg))
            {
                n->wander = true;
            }
            break;

        case ACT_RIVAL_PICKS:
            game.rival = arg;
            game.rival_picked = true;
            home.remove_pet(arg);
            break;

        case ACT_DELANEY_LEAVES:
            if(person* k = home.find(DELANEY); k && room->info().mat_x >= 0 && npc_path(*k, room->info().mat_x, room->info().mat_y))
            {
                delaney_leaving = true;
            }
            else
            {
                home.remove_person(DELANEY);
                story.resume();
            }
            break;

        default:
            break;
        }
    };

    // A wild critter jumps out: two white flashes, a fade to black, then the battle (Overworld.startEncounter).
    // A trainer battle has one flash and a quicker fade (startTrainerBattle).
    auto encounter = [&](const battle_setup& setup)
    {
        banner.hide();   // now: its tiles are only given back at the next frame, and the battle needs the room
        sound::play(sound::fx::SFX_ENCOUNTER);
        bool coach = setup.trainer >= 0;
        int white_end = coach ? 16 : 31, total = coach ? 36 : 48, black = coach ? 18 : 16;

        for(int f = 0; f < total; ++f)
        {
            if(f < white_end)
            {
                int w = f < 8 ? 8 - f : ! coach && f >= 16 && f < 24 ? 24 - f : 0;
                bn::bg_palettes::set_fade(bn::color(31, 31, 31), bn::fixed(w) / 8);
                bn::sprite_palettes::set_fade(bn::color(31, 31, 31), bn::fixed(w) / 8);
            }
            else
            {
                bn::bg_palettes::set_fade(bn::color(0, 0, 0), bn::fixed(bn::min(f - white_end, black)) / black);
                bn::sprite_palettes::set_fade(bn::color(0, 0, 0), bn::fixed(bn::min(f - white_end, black)) / black);
            }

            input::set_busy(true);
            sound::update();
            bn::core::update();
            input::update();
        }

        int ptx = 0, pty = 0, pfacing = DOWN;
        bool had_partner = partner.has_value(), partner_hidden = false;

        if(partner)
        {
            ptx = partner->tx;
            pty = partner->ty;
            pfacing = partner->facing;
            partner_hidden = partner->hidden || (ptx == tx && pty == ty);   // still tucked away under him
        }

        grass.reset();

        glints.reset();
        lights.reset();
        del_out.reset();
        ray_sprite.reset();
        gate_sprites.clear();
        eagle_sprite.reset();
        zap_sprite.reset();
        family_car.reset();

        banner.hide();
        world.reset();
        partner.reset();
        trainers::hide();
        player.set_visible(false);
        // one black frame: Butano gives the world's video memory back at the next update, and the woods backdrop
        // (563 tiles) needs nearly all of it
        sound::update();
        bn::core::update();
        bn::bg_palettes::set_fade(bn::color(0, 0, 0), 0);
        bn::sprite_palettes::set_fade(bn::color(0, 0, 0), 0);

        int result = run_battle(talk, setup);

        if(coach && result == RESULT_WIN && setup.trainer != trainer_data::DELANEY && setup.trainer != trainer_data::DELANEY_FINALE)
        {
            game.trainer_day[setup.trainer] = int16_t(game.day);   // beaten today: a rematch tomorrow
        }

        set_fade(FADE_FRAMES);
        sound::update();
        bn::core::update();   // a black frame: the battle's video memory comes back
        world.emplace();
        dress_world(*world);
        grass.emplace();
        glints.emplace();
        lights.emplace();
        player.set_visible(true);

        if(had_partner)
        {
            partner.emplace(game.partner, ptx, pty, pfacing, partner_hidden);
        }

        if(result == RESULT_LOSE)
        {
            // Fletcher hurried home: Mom is waiting by the door (whiteout)
            game.whiteout = true;
            go_room = room_info::HOME1;
            go_x = 3;
            go_y = 4;
            go_facing = RIGHT;
            fade_step = FADE_FRAMES;
        }
        else
        {
            fade_step = -FADE_FRAMES;
        }
    };

    // put the world (or room), Fletcher, his partner and the people where they are this frame
    int deep_k = 0, gloom_k = 0;   // how much of the Dark Forest's shade and the woods' gloom shows (0..1000)

    // floatNote: a little music note that drifts up and to one side (Sine.easeOut, 1.3 s), then it's gone. Ray's
    // guitar and the birdhouse chirps (frames 0-3: Ray's colors, 4: the birdhouses' cream).
    struct float_note_t
    {
        bn::sprite_ptr sprite;
        int x, y, dx, age;
    };

    bn::vector<float_note_t, 6> notes;
    int ray_note_clock = 0;
    auto float_note = [&](int x, int y, int color)
    {
        if(notes.full())
        {
            return;
        }

        bn::optional<bn::sprite_ptr> s = bn::sprite_items::music_note.create_sprite_optional(0, 0, color);

        if(s)
        {
            s->set_bg_priority(player.bg_priority());
            s->set_z_order(-32000);   // (in front of everyone)
            s->set_visible(false);    // (placed on the next frame)
            notes.push_back(float_note_t{ bn::move(*s), x + rng.get_int(11) - 5, y, rng.get_int(2) ? -4 : 4, 0 });
        }
    };

    auto draw_scene = [&](bool moving)
    {
            if(partner)
            {
                // followerSpecies: the team's lead walks behind him if it's one of the pets, and not while fainted
                const critter* lead = game.party.empty() ? nullptr : &game.party[0];
                int want = lead && lead->species >= PEPPER && lead->species <= CINDER ? int(lead->species) : -1;

                if(want >= 0 && partner->species != want)
                {
                    int ptx = partner->tx, pty = partner->ty, pfacing = partner->facing;
                    bool phidden = partner->hidden;
                    partner.reset();
                    partner.emplace(want, ptx, pty, pfacing, phidden);
                }

                if(want < 0 || lead->hp <= 0 || ! save::opts().follow)
                {
                    partner->hidden = true;   // Partner Follows: Off, or no pet in the lead
                }
            }

            int frame = facing * 3 + (moving ? WALK_CYCLE[anim_step] : 0);
            bn::color wash;
            bn::fixed wash_k;
            outdoor_wash(wash, wash_k);

            if(! world)
            {
                wash_k = 0;
            }

            // Under the trees (setupGloom, drawDeep): a dark wash faded in and out, with a circle of light around
            // Fletcher. In Zone 7's Dark Forest it's darker the deeper he goes, the HEADLAMP throws a beam the way he
            // faces, and the cabin's windows, lanterns and fire glow.
            night_lights::forest woods;
            {
                bool yard = tx >= 13 && tx <= 34 && ty >= 321 && ty <= 342;
                bool trees = world && in_woods(tx, ty);
                bool deep_on = world && zone_at(tx, ty) == 7 && (trees || yard);
                deep_k = bn::clamp(deep_k + (deep_on ? 60 : -60), 0, 1000);
                gloom_k = bn::clamp(gloom_k + (trees && ! deep_on ? 37 : -37), 0, 1000);
                bool lamp = game.bag[mon_data::IT_HEADLAMP];

                if(deep_k > 0)
                {
                    // deepness: 0 at the edge of the woods (or far from the cabin), 1 near it (the clearing: 0.55)
                    int dx = 2 * tx - 47, dy = 2 * ty - 663, d2 = (dx * dx + dy * dy) / 4, d = 0;

                    while((d + 1) * (d + 1) <= d2)
                    {
                        ++d;
                    }

                    int deep = yard ? 550 : bn::clamp((60 - d) * 1000 / 46, 0, 1000);
                    woods.shade = (yard ? 660 : 840 + 140 * deep / 1000) * deep_k / 1000;
                    woods.circle = lamp ? 54 - 18 * deep / 1000 : 34 - 20 * deep / 1000;
                    woods.beam = lamp;
                    woods.cabin = true;
                    woods.lanterns = game.lanterns;
                    woods.fireflies = deep_k > 500 ? 3 + 6 * bn::max(deep, yard ? 700 : 0) / 1000 : 0;
                }
                else if(gloom_k > 0)
                {
                    woods.shade = 600 * gloom_k / 1000;
                    woods.circle = lamp ? 60 : 34;
                }

                woods.beam_dx = facing == LEFT ? -1 : facing == RIGHT ? 1 : 0;
                woods.beam_dy = facing == UP ? -1 : facing == DOWN ? 1 : 0;
                woods.ui_top = banner.bottom();
                woods.ui_right = banner.right();
                woods.ui_bottom = talk.open() ? 104 : 160;

                if(world)
                {
                    world->set_blending(woods.shade > 0);
                }
            }

            set_shade(wash, wash_k);

            if(world)
            {
                world->set_shade(wash, wash_k);
            }
            // walking uses the player sheet; running and riding use Fletcher's bonus sheets (engine.js walkAnim)
            const bn::sprite_item& sheet = world && game.biking ? bn::sprite_items::fletcher_bike
                                         : moving && step_frames == RUN_FRAMES ? bn::sprite_items::fletcher_run
                                         : bn::sprite_items::fletcher;

            if(&sheet != player_sheet)
            {
                player_sheet = &sheet;
                player.set_item(sheet, frame);
            }
            else
            {
                player.set_tiles(sheet.tiles_item(), frame);
            }

            int left, top;

            if(world)
            {
                int view_x = bn::clamp(px + cam_dx + TILE / 2 - 120, 0, WORLD_W - 240);
                int view_y = bn::clamp(py + cam_dy + TILE / 2 - 80, 0, WORLD_H - 160);
                world->set_view(view_x, view_y);
                left = -view_x;
                top = -view_y;
            }
            else
            {
                left = room->left();
                top = room->top();
            }

            player.set_bg_priority(walker_priority(px, py));

            // Web game anchors the 32x32 person at (0.5, 0.75) of a tile's center: sprite center = tile center - 8 px up.
            // Sprite positions are relative to the screen center.
            player.set_position(left + px + TILE / 2 - 120, top + py - 80 - hop_lift);
            int player_z = walker_z(top + py);
            player.set_z_order(player_z);
            shade(player);

            if(grass)
            {
                grass->update(px + TILE / 2, py + TILE / 2, -left, -top, player_z);
            }

            if(partner)
            {
                partner->draw(left, top);
            }

            for(int i = 0; i < notes.size(); )
            {
                float_note_t& n = notes[i];

                if(! world || ++n.age > 78)
                {
                    notes.erase(notes.begin() + i);
                    continue;
                }

                int k = n.age * 1000 / 78, e = 1000 - (1000 - k) * (1000 - k) / 1000;
                n.sprite.set_position(left + n.x + n.dx * e / 1000 - 120, top + n.y - 14 * e / 1000 - 80);
                n.sprite.set_visible(true);
                ++i;
            }

            for(person& n : home.people)
            {
                n.draw(left, top);
            }

            for(house_pet& a : home.pets)
            {
                a.draw(left, top);
            }

            if(room)
            {
                // walkers that overlap share a layer (people.h)
                add_layered(player, px, py);

                if(partner)
                {
                    add_layered(partner->sprite(), partner->px(), partner->py());
                }

                for(person& n : home.people)
                {
                    add_layered(n.sprite(), n.px(), n.py());
                }

                for(house_pet& a : home.pets)
                {
                    add_layered(a.sprite(), a.tx * TILE, a.ty * TILE);
                }

                settle_layers();
            }

            if(world)
            {
                trainers::draw(left, top);

                for(person& v : visitors)
                {
                    v.draw(left, top);
                }
            }

            if(glints)
            {
                glints->draw(left, top);
            }

            // setupThornton: every 650 ms a little spark crackles somewhere on his car, then fades (380 ms)
            if(world && game.zone >= 8 && bn::abs(tx - 21) <= 16 && bn::abs(ty - 201) <= 12 && ! trainers::boss_beaten("thornton"))
            {
                if(++zap_clock >= 39)
                {
                    zap_clock = 0;
                    zap_x = 21 * TILE + 4 + rng.get_int(24);
                    zap_y = 201 * TILE + 4 + rng.get_int(20);

                    if(! zap_sprite)
                    {
                        zap_sprite = bn::sprite_items::zap.create_sprite_optional(0, 0);
                    }

                    if(zap_sprite)
                    {
                        zap_sprite->set_horizontal_flip(rng.get_int(2));
                        zap_sprite->set_z_order(-5);
                    }
                }

                if(zap_sprite)
                {
                    zap_sprite->set_visible(zap_clock < 23 && (zap_clock < 7 || zap_clock % 4 < 2));   // (it flickers out)
                    zap_sprite->set_position(left + zap_x - 120, top + zap_y - 80);
                }
            }
            else
            {
                zap_sprite.reset();
            }

            if(world && ! car_out && bn::abs(tx - PARK_X) <= 12 && bn::abs(ty - PARK_Y) <= 9)
            {
                if(! family_car)
                {
                    family_car = bn::sprite_items::mom_car.create_sprite_optional(0, 0, 1);   // (the rear view: nose in)
                }

                if(family_car)
                {
                    family_car->set_position(left + PARK_X * TILE + 16 - 120, top + PARK_Y * TILE + 16 - 80);
                    family_car->set_z_order(walker_z(top + (PARK_Y + 1) * TILE));
                    shade(*family_car);
                }
            }
            else
            {
                family_car.reset();
            }

            if(world && eagle_here() && bn::abs(tx - EAGLE_X) <= 10 && bn::abs(ty - EAGLE_Y) <= 8)
            {
                if(! eagle_sprite)
                {
                    eagle_sprite = bn::sprite_items::eagle_perch.create_sprite_optional(0, 0);
                }

                if(eagle_sprite)
                {
                    eagle_sprite->set_tiles(bn::sprite_items::eagle_perch.tiles_item(), (game.play_frames % 180) < 24 ? 1 : 0);
                    eagle_sprite->set_position(left + EAGLE_X * TILE + TILE / 2 - 120, top + EAGLE_Y * TILE - 80);
                    eagle_sprite->set_z_order(walker_z(top + EAGLE_Y * TILE));
                    shade(*eagle_sprite);
                }
            }
            else
            {
                eagle_sprite.reset();
            }

            if(world && game.rival >= 0 && (game.del_waiting || del_exit || game.game_done))
            {
                if(! del_out)
                {
                    del_out.emplace(DELANEY, person_item(DELANEY), del_x, del_y, del_facing, false);
                }

                del_out->draw(left, top);
            }
            else
            {
                del_out.reset();
            }

            if(world && game.zone >= 4 && bn::abs(tx - RAY_X) <= 9 && bn::abs(ty - RAY_Y) <= 7)
            {
                if(! ray_sprite)
                {
                    ray_sprite = bn::sprite_items::tw_ray.create_sprite_optional(0, 0);
                }

                if(ray_sprite)
                {
                    // ray-strum: frames 0 and 1 at 4 a second
                    ray_sprite->set_tiles(bn::sprite_items::tw_ray.tiles_item(), (game.play_frames / 15) % 2);
                    ray_sprite->set_position(left + RAY_X * TILE + TILE / 2 - 120, top + RAY_Y * TILE - 80);
                    ray_sprite->set_z_order(walker_z(top + RAY_Y * TILE));
                    shade(*ray_sprite);

                    // a note now and then within 12 tiles (every 1.1 s), lots while you listen (every 0.38 s)
                    int ndx = tx - RAY_X, ndy = ty - RAY_Y;

                    if(++ray_note_clock >= (ray_listen ? 23 : 66) && ndx * ndx + ndy * ndy <= 12 * 12)
                    {
                        ray_note_clock = 0;
                        float_note(RAY_X * TILE + TILE / 2 + 6, RAY_Y * TILE + TILE / 2 - 22, rng.get_int(ray_listen ? 4 : 3));
                    }
                }
            }
            else
            {
                ray_sprite.reset();
            }

            // setupThorntonGate: the gates (shut or open), the keypad and the package, near the cul-de-sac
            if(world && game.zone >= 8 && tx <= 46 && ty >= 190 && ty <= 232)
            {
                bool open = thorn_gate_open();
                // frame, the art's top-left in world pixels, the tile row it stands on
                const int pieces[4][4] = { { open ? 1 : 0, 14 * TILE, 214 * TILE - 22, 213 },
                                           { open ? 3 : 2, 31 * TILE + 5, 212 * TILE - 52, 211 },
                                           { 4, 16 * TILE + 4, 213 * TILE + 2, 213 },
                                           { 5, 18 * TILE + 2, 214 * TILE + 4, 214 } };
                int n = open ? 3 : 4;

                if(gate_sprites.size() != n)
                {
                    gate_sprites.clear();

                    for(int i = 0; i < n; ++i)
                    {
                        if(bn::optional<bn::sprite_ptr> s = bn::sprite_items::st_gate.create_sprite_optional(0, 0, pieces[i][0]))
                        {
                            gate_sprites.push_back(bn::move(*s));
                        }
                    }
                }

                for(int i = 0; i < gate_sprites.size(); ++i)
                {
                    bn::sprite_ptr& s = gate_sprites[i];
                    s.set_tiles(bn::sprite_items::st_gate.tiles_item(), pieces[i][0]);
                    s.set_position(left + pieces[i][1] + 16 - 120, top + pieces[i][2] + 32 - 80);
                    s.set_z_order(walker_z(top + pieces[i][3] * TILE));
                    shade(s);
                }
            }
            else
            {
                gate_sprites.clear();
            }

            if(lights)
            {
                lights->update(-left, -top, px + TILE / 2, py + TILE / 2, wash, wash_k, &woods);
            }
    };

    // ------------------------------------------------------------ route trainers (engine.js spawnTrainers...)

    struct trainer_ground : trainers::ground
    {
        bn::optional<world_map>& w;

        explicit trainer_ground(bn::optional<world_map>& w_) :
            w(w_)
        {
        }

        // npcKeepOff: not on a door or the tile under one
        [[nodiscard]] bool keep_off(int x, int y) const override
        {
            return w->blocked(x, y) || door_room(x, y) >= 0 || door_room(x, y - 1) >= 0 || clue_at(x, y) >= 0 || item_at(x, y, false) >= 0 || gate_shut(x, y) || (x == EAGLE_X && y == EAGLE_Y && eagle_here());
        }

        [[nodiscard]] bool blocked(int x, int y) const override
        {
            return w->blocked(x, y);
        }
    };

    trainer_ground ground(world);

    // checkStreet: the sign with the street's name when he walks onto another one
    auto check_street = [&]()
    {
        int id = street_at(tx, ty);

        if(id && id != last_street)
        {
            banner.show(street_data::NAMES[id - 1]);
        }

        if(id)
        {
            last_street = id;
        }
    };

    // soundHint
    auto hint_at = [&](int zone)
    {
        const sound_hint* h = nullptr;

        for(const sound_hint& k : SOUND_HINTS)
        {
            if(k.zone == zone)
            {
                h = &k;
            }
        }

        int boss = h ? trainers::boss_index(h->boss) : -1;

        if(boss < 0 || (h->after && ! trainers::boss_beaten(h->after)) || trainers::boss_beaten(h->boss))
        {
            hint_band = -1;
            return;
        }

        const trainer_data::trainer& b = trainer_data::TRAINERS[boss];
        int dx = tx - b.x, dy = ty - b.y, d2 = dx * dx + dy * dy;
        int band = 4;

        for(int i = 4; i >= 0; --i)
        {
            if(d2 <= h->bands[i] * h->bands[i])
            {
                band = i;
            }
        }

        ++hint_steps;

        if(band != hint_band || hint_steps % 6 == 0)
        {
            sound::play(sound::fx(h->fx), 0, HINT_VOL[band]);
        }

        if(band != hint_band || hint_steps >= 12)
        {
            hint_band = band;
            hint_steps = 0;
            banner.show(h->lines[band]);
        }
    };

    // the screen's top-left in world pixels (as draw_scene sets it)
    auto view_x_of = [&]() { return bn::clamp(px + cam_dx + TILE / 2 - 120, 0, WORLD_W - 240); };
    auto view_y_of = [&]() { return bn::clamp(py + cam_dy + TILE / 2 - 80, 0, WORLD_H - 160); };

    auto tick_trainers = [&](bool paused)
    {
        // where he stands: the tile he's leaving while he steps, else his own (Iona stops when he stands in her
        // lane). While Dad is turning him back, the tile behind him stays his, so nobody walks into his way out.
        int ptx = step_frames ? from_x / TILE : turn_back >= 0 ? tx + DIR_DX[turn_back] : tx;
        int pty = step_frames ? from_y / TILE : turn_back >= 0 ? ty + DIR_DY[turn_back] : ty;
        trainers::update(ground, view_x_of(), view_y_of(), paused, ptx, pty, tx, ty,
                         partner ? partner->tx : -1, partner ? partner->ty : -1);
    };

    // one frame of a scene that plays by itself (no walking): the trainers keep moving, the dialog types
    auto still_frame = [&]()
    {
        if(world)
        {
            tick_trainers(true);   // (indoors the camera is a room's: no trainers there)
        }

        if(partner)
        {
            partner->update(false);
        }

        if(talk.open())
        {
            talk.update();
        }

        draw_scene(false);
        input::set_busy(true);
        sound::update();
        bn::core::update();
        input::update();
    };

    int cur_speaker = -1;   // who says say_and_wait's lines (faces::id): a trainer while you talk to them

    // clears cur_speaker when the talk is over, however it ends
    struct speaking
    {
        int& who;

        ~speaking()
        {
            who = -1;
        }
    };

    auto say_and_wait = [&](const char* const* lines, int count)
    {
        talk.set_speaker(cur_speaker);
        talk.say(lines, count);

        while(talk.open())
        {
            still_frame();
        }
    };

    // soundClue: the clues you hear (Zone 3's whistle: after Toby, at dusk, near the edge of the woods)
    auto sound_clue = [&](int zone)
    {
        for(int i = 0; i < trainer_data::CLUE_COUNT; ++i)
        {
            const trainer_data::clue& c = trainer_data::CLUES[i];

            if(c.x >= 0 || c.zone != zone || (game.clues & (1u << i)))
            {
                continue;
            }

            if(c.item != mon_data::IT_WHISTLE_NOTE || ! trainers::boss_beaten("toby") ||
               game.clock < 18 * 60 || game.clock >= 20 * 60 || ! woods_near(tx, ty, 3))
            {
                continue;
            }

            game.clues |= 1u << i;
            game.bag[c.item] = 1;
            anim_step = 0;
            anim_clock = 0;
            say_and_wait(c.lines, c.line_count);
            say_and_wait(c.think, c.think_count);
            talk.say(&c.got, 1);
            return true;
        }

        return false;
    };

    // startTrainerBattle: their team at their zone's level, then the battle
    auto trainer_battle = [&](int index, bool rematch = false)
    {
        const trainer_data::trainer& t = trainer_data::TRAINERS[index];
        battle_setup setup;
        setup.trainer = index;
        setup.backdrop = backdrop_at(tx, ty);
        setup.team_count = t.team_count;

        for(int i = 0; i < t.team_count; ++i)
        {
            int level = rematch ? 39 + t.zone + (i == t.team_count - 1 ? 1 : 0) : t.team[i].level;
            setup.team[i] = make_critter(t.team[i].species, level);

            if(t.team[i].move_count)
            {
                critter& m = setup.team[i];
                m.move_count = uint8_t(t.team[i].move_count);

                for(int k = 0; k < m.move_count; ++k)
                {
                    m.moves[k] = uint8_t(t.team[i].moves[k]);
                    m.pp[k] = uint8_t(mon_data::MOVE_LIST[m.moves[k]].pp);
                }
            }
        }

        setup.foe = setup.team[0];
        setup.rematch = rematch && t.boss;
        anim_step = 0;
        anim_clock = 0;
        encounter(setup);
    };

    // trainerSpots: a "!" over their head, they walk up to him, say their piece, and the battle starts
    auto trainer_spots = [&](int index, int distance)
    {
        anim_step = 0;
        anim_clock = 0;
        sound::play(sound::fx::SFX_TRAINER);
        bn::optional<bn::sprite_ptr> bang = bn::sprite_items::exclaim.create_sprite_optional(0, 0);   // an extra: skipped if no room
        if(bang)
        {
            bang->set_z_order(-10);
        }
        int t_tx, t_ty, t_facing;
        trainers::where(index, t_tx, t_ty, t_facing);

        auto place_bang = [&](int lift)
        {
            int left = -view_x_of(), top = -view_y_of();
            person* w = trainers::walker(index);
            int bx = w ? w->px() : t_tx * TILE, by = w ? w->py() : t_ty * TILE;
            if(bang)
            {
                bang->set_position(left + bx + TILE / 2 - 120, top + by + TILE / 2 - 30 - lift - 80);
            }
        };

        // the bubble hops up 3 px and back (120 ms each way), then they set off after 650 ms
        for(int f = 0; f < 39; ++f)
        {
            place_bang(f < 7 ? f * 3 / 7 : f < 14 ? (14 - f) * 3 / 7 : 0);
            still_frame();
        }

        for(int k = 0; k < distance - 1; ++k)
        {
            if(person* w = trainers::walker(index))
            {
                w->step(t_facing, 14);   // WALK_MS
            }

            do
            {
                place_bang(0);
                still_frame();
            }
            while(trainers::walker(index) && trainers::walker(index)->moving());
        }

        facing = OPPOSITE[t_facing];
        place_bang(0);
        const trainer_data::trainer& t = trainer_data::TRAINERS[index];
        if(bang)
        {
            bang->set_visible(false);
        }
        cur_speaker = faces::of(t.id);
        say_and_wait(t.intro, t.intro_count);
        cur_speaker = -1;
        trainer_battle(index);
    };

    // Overworld.birdhouse: a bird fact at each station, and a thank-you for checking all five
    auto birdhouse = [&](int x, int y)
    {
        int i = 0;

        while(i < 4 && (BIRDHOUSES[i][0] != x || BIRDHOUSES[i][1] != y))
        {
            ++i;
        }

        bn::string_view lines[6];
        int n = 0;
        lines[n++] = BIRD_FACTS[i];

        if(! is_night() && roll(100) < 35)
        {
            lines[n++] = "A BIRDMORE is peeking out of the little round door!";
        }

        bn::string<48> count;

        if(! (game.birdhouses & (1 << i)))
        {
            game.birdhouses |= 1 << i;
            int seen = birdhouse_count();

            if(seen >= 5)
            {
                game.bag[mon_data::IT_NET] += 3;
                lines[n++] = "That's all 5 birdhouse stations!";
                lines[n++] = "There's a note tucked inside: \"Thanks for watching the birds! Here are 3 Critter Nets.\"";
                lines[n++] = "Fletcher got 3 Critter Nets!";

                if(! trainers::boss_beaten("greta"))
                {
                    lines[n++] = "The note says more: \"Miss Greta, the fishing lady, will want to hear about the birds. She's at the end of the pier!\"";
                }
            }
            else
            {
                count = "You've checked ";
                count.push_back(char('0' + seen));
                count.append(" of 5 birdhouse stations.");
                lines[n++] = count;

                if(! trainers::boss_beaten("greta"))
                {
                    lines[n++] = BIRD_NOTES[bn::min(seen, 4) - 1];
                }
            }

            save_due = true;
        }

        talk.say_views(lines, n);

        while(talk.open())
        {
            still_frame();
        }
    };

    // birdhouseChirps: until all five are checked, the nearest unchecked one within earshot tweets every 2.2 s
    int chirp_clock = 0;
    auto birdhouse_chirps = [&]()
    {
        if(game.zone < 4 || birdhouse_count() >= 5 || ++chirp_clock < 132)
        {
            return;
        }

        chirp_clock = 0;
        int best = -1, best_d2 = BIRD_EAR * BIRD_EAR + 1;

        for(int i = 0; i < 5; ++i)
        {
            int dx = tx - BIRDHOUSES[i][0], dy = ty - BIRDHOUSES[i][1], d2 = dx * dx + dy * dy;

            if(! (game.birdhouses & (1 << i)) && d2 < best_d2)
            {
                best = i;
                best_d2 = d2;
            }
        }

        if(best >= 0)
        {
            int d = 0;

            while((d + 1) * (d + 1) <= best_d2)
            {
                ++d;
            }

            sound::play(sound::fx::SFX_TWEET, 0, bn::max(bn::fixed(0.12), bn::fixed(1) - bn::fixed(d) / BIRD_EAR));

            if(d <= 9)
            {
                float_note(BIRDHOUSES[best][0] * TILE + TILE / 2, BIRDHOUSES[best][1] * TILE - 14, 4);
            }
        }
    };

    // back from a battle he won: fade the world in now, for the lines that come after
    auto fade_in_now = [&]()
    {
        while(fade_step < 0)
        {
            ++fade_step;
            set_fade(-fade_step);
            still_frame();
        }
    };

    // rematchWon: the first time, their piece of the Libertalon legend
    auto rematch_won = [&](int index, int e)
    {
        game.rematch_day[e] = game.day;
        save_due = true;

        if(game.eagle_clues & (1 << e))
        {
            const char* again = "You win again! Come back tomorrow. I'll be ready!";
            say_and_wait(&again, 1);
            return;
        }

        constexpr const char* LORE[8][4] = {
            { "I rode my bike super early this morning. A HUGE bird flew right over Fawn Drive!", "It had a white head and a yellow beak. Like a bald eagle!",
              "But its wings shined like metal. Weird, right?", nullptr },
            { "Guess what my radio picked up? People all over town are seeing a giant eagle.", "Nobody knows what kind of critter it is. A mystery! Over and out!",
              nullptr, nullptr },
            { "The giant eagle? I saw it! It caught a fish right out of the air. SO fast!", "Then it flew off toward Fawn Pond.", nullptr, nullptr },
            { "Eagles love fish, dear. That's why it visits my pond.", "My grandpa told me about that eagle. He said it lands right where the pier meets the shore.",
              nullptr, nullptr },
            { "Want to hear a joke? What do you call an eagle that plays the piano? TALON-ted! Ha!",
              "Okay, okay, a real clue. The eagle only comes in the MORNING. Early bird, get it?", nullptr, nullptr },
            { "Coach Rhea says the mystery eagle only lands for a really strong trainer.", "Somebody who beat EVERY boss... twice!", nullptr, nullptr },
            { "A giant eagle? I haven't heard about that in a long, long time.", "When I was a boy, folks said it watched over this whole neighborhood from the sky.",
              "Steel feathers. Eyes that see everything. It only comes down for a trainer with a kind heart.", "If it lands for you, be brave. And be gentle." },
            { "A real mythical critter? You'll need the best net there is.", "My GOLDEN NET never misses. Save it for that eagle!", nullptr, nullptr },
        };
        game.eagle_clues |= 1 << e;
        const char* lines[5] = { "Wow. You're even stronger now!" };
        int n = 1;

        while(n < 5 && LORE[e][n - 1])
        {
            lines[n] = LORE[e][n - 1];
            ++n;
        }

        say_and_wait(lines, n);

        if(bn::string_view(trainer_data::TRAINERS[index].id) == "thornton" && ! game.bag[mon_data::IT_GOLDEN_NET] && ! eagle_caught())
        {
            const char* wait = "Wait, you used your GOLDEN NET already? Here, take another one.";
            say_and_wait(&wait, 1);
            game.bag[mon_data::IT_GOLDEN_NET] = 1;
            const char* got = "Fletcher got a GOLDEN NET!";
            say_and_wait(&got, 1);
        }

        sound::play(sound::fx::SFX_ITEM);
        bn::string<80> note("Fletcher wrote it in his notebook. Mystery Critter Clues: ");
        note.push_back(char('0' + __builtin_popcount(game.eagle_clues)));
        note.append(" of 8.");
        bn::string_view nv[1] = { note };
        talk.say_views(nv, 1);

        while(talk.open())
        {
            still_frame();
        }

        if(eagle_ready() && ! eagle_caught())
        {
            cur_speaker = faces::FLETCHER;   // (thinking out loud)
            const char* every[3] = { "That's every clue!", "The giant eagle lands where the pier meets the shore at Fawn Pond...",
                                     "...in the morning. I'll be there!" };
            say_and_wait(every, 3);
        }
    };

    // eagleTalk: it spreads its wings and battles (a wild battle, Lv 50; the GOLDEN NET always works)
    // ---------- Mom's car (engine.js makeCar, driveCells, roadOut, ridePickup, rideIntoDriveway) ----------
    // A car spot is the top-left of a 2x2 footprint that is all road (or driveway, on the way home) with nothing in it.
    auto car_fits = [&](int x, int y)
    {
        for(int dy = 0; dy < 2; ++dy)
        {
            for(int dx = 0; dx < 2; ++dx)
            {
                if(! is_road(x + dx, y + dy) || world->blocked(x + dx, y + dy) || trainers::at(x + dx, y + dy) >= 0 ||
                   parked_at(x + dx, y + dy))
                {
                    return false;
                }
            }
        }

        return true;
    };

    // roadOut: the road route from a car spot to the nearest spot fully off the view (view_x, view_y: its top-left
    // in world pixels), favoring straight driving (each turn costs 3 tiles) and setting off `dir` if it can (-1: any
    // way). The route goes in car_cells, from the spot out.
    bn::vector<bn::point, 96> car_cells;
    auto road_out = [&](int sx, int sy, int dir, int view_x, int view_y) -> bool
    {
        constexpr int W = 20, S = 2 * W + 1, STATES = S * S * 5;
        static BN_DATA_EWRAM_BSS int16_t cost[STATES];
        static BN_DATA_EWRAM_BSS int16_t prev[STATES];
        static BN_DATA_EWRAM_BSS uint8_t fits[S * S];
        static BN_DATA_EWRAM_BSS uint8_t queued[STATES];
        static BN_DATA_EWRAM_BSS int16_t fifo[STATES];
        car_cells.clear();
        int ox = sx - W, oy = sy - W;

        for(int y = 0; y < S; ++y)
        {
            for(int x = 0; x < S; ++x)
            {
                fits[y * S + x] = car_fits(ox + x, oy + y);
            }
        }

        for(int i = 0; i < STATES; ++i)
        {
            cost[i] = 0x7fff;
            prev[i] = -1;
            queued[i] = 0;
        }

        // a state: (y * S + x) * 5 + the way it's driving (4: hasn't moved yet)
        int start_state = (W * S + W) * 5 + (dir < 0 ? 4 : dir);
        int qh = 0, qn = 1;
        cost[start_state] = 0;
        fifo[0] = int16_t(start_state);
        queued[start_state] = 1;

        while(qn)
        {
            int s = fifo[qh];
            qh = (qh + 1) % STATES;
            --qn;
            queued[s] = 0;
            int cell = s / 5, d = s % 5, x = cell % S, y = cell / S;

            for(int nd = 0; nd < 4; ++nd)
            {
                int nx = x + DIR_DX[nd], ny = y + DIR_DY[nd];

                if(nx < 0 || ny < 0 || nx >= S || ny >= S || ! fits[ny * S + nx])
                {
                    continue;
                }

                int ns = (ny * S + nx) * 5 + nd, c = cost[s] + 1 + (d < 4 && nd != d ? 3 : 0);

                if(c < cost[ns])
                {
                    cost[ns] = int16_t(c);
                    prev[ns] = int16_t(s);

                    if(! queued[ns])
                    {
                        queued[ns] = 1;
                        fifo[(qh + qn) % STATES] = int16_t(ns);
                        ++qn;
                    }
                }
            }
        }

        int goal = -1;

        for(int s = 0; s < STATES; ++s)
        {
            int cell = s / 5, x = ox + cell % S, y = oy + cell / S;
            bool off = x * TILE + 32 <= view_x - 8 || x * TILE >= view_x + 240 + 8 || y * TILE + 32 <= view_y - 8 ||
                       y * TILE >= view_y + 160 + 8;

            if(off && cost[s] < 0x7fff && (goal < 0 || cost[s] < cost[goal]))
            {
                goal = s;
            }
        }

        if(goal < 0)
        {
            return false;
        }

        for(int s = goal; s >= 0 && ! car_cells.full(); s = prev[s])
        {
            car_cells.push_back(bn::point(ox + (s / 5) % S, oy + (s / 5) / S));
        }

        if(car_cells.full())
        {
            return false;
        }

        for(int i = 0, j = car_cells.size() - 1; i < j; ++i, --j)
        {
            bn::swap(car_cells[i], car_cells[j]);
        }

        return true;
    };

    auto reverse_cells = [&]()
    {
        for(int i = 0, j = car_cells.size() - 1; i < j; ++i, --j)
        {
            bn::swap(car_cells[i], car_cells[j]);
        }
    };

    // the moving car: its top-left in world pixels and the way it points (0 front: down the screen, 1 rear: up,
    // 2 left, 3 right). It's lit (no night wash on it): its headlights are on.
    bn::optional<bn::sprite_ptr> car;
    const bn::sprite_item* car_item = &bn::sprite_items::mom_car;   // (Clark's blue SUV in his drop-off)
    int car_x = 0, car_y = 0, car_view = 0;
    bn::vector<bn::sprite_ptr, 8> honk;
    int honk_y = 0;

    auto car_set_view = [&](int v)
    {
        car_view = v;
        car->set_tiles(car_item->tiles_item(), v >= 2 ? 2 : v);
        car->set_horizontal_flip(v == 3);
    };

    auto car_frame = [&](bool moving)
    {
        int left = -bn::clamp(px + cam_dx + TILE / 2 - 120, 0, WORLD_W - 240), top = -bn::clamp(py + cam_dy + TILE / 2 - 80, 0, WORLD_H - 160);

        if(car)
        {
            car->set_position(left + car_x + 16 - 120, top + car_y + 16 - 80);
            car->set_z_order(walker_z(top + car_y + TILE));

            if(lights)
            {
                // car.sync: the headlight pools just ahead of the nose
                if(car_view == 0)
                {
                    lights->set_beams(2, car_x + 7, car_y + 38, car_x + 25, car_y + 38);
                }
                else if(car_view == 1)
                {
                    lights->set_beams(2, car_x + 7, car_y - 6, car_x + 25, car_y - 6);
                }
                else
                {
                    lights->set_beams(1, car_view == 2 ? car_x - 16 : car_x + 48, car_y + 18);
                }
            }
        }

        for(bn::sprite_ptr& h : honk)
        {
            h.set_y(top + honk_y - 80);
        }

        tick_trainers(true);

        if(partner)
        {
            partner->update(moving);
        }

        draw_scene(moving);
        input::set_busy(true);
        sound::update();
        bn::core::update();
        input::update();
    };

    // driveCells: one leg for each straight stretch of car_cells, frames_per_tile each tile; the last one eases in
    auto car_drive = [&](int frames_per_tile, bool ease)
    {
        int i = 1;

        while(i < car_cells.size())
        {
            int dx = car_cells[i].x() - car_cells[i - 1].x(), dy = car_cells[i].y() - car_cells[i - 1].y();
            int v = dx < 0 ? 2 : dx > 0 ? 3 : dy < 0 ? 1 : 0;
            int j = i;

            while(j + 1 < car_cells.size() && car_cells[j + 1].x() - car_cells[j].x() == dx &&
                  car_cells[j + 1].y() - car_cells[j].y() == dy)
            {
                ++j;
            }

            bool last = j + 1 >= car_cells.size(), turned = v != car_view;
            car_set_view(v);

            for(int f = 0; turned && f < 4; ++f)
            {
                car_frame(false);
            }

            int x0 = car_x, y0 = car_y, x1 = car_cells[j].x() * TILE, y1 = car_cells[j].y() * TILE;
            int n = (j - i + 1) * frames_per_tile;

            for(int f = 1; f <= n; ++f)
            {
                int k = f * 1000 / n;

                if(last && ease)
                {
                    k = 1000 - (1000 - k) * (1000 - k) / 1000;   // Quad.easeOut
                }

                car_x = x0 + (x1 - x0) * k / 1000;
                car_y = y0 + (y1 - y0) * k / 1000;
                car_frame(false);
            }

            i = j + 1;
        }
    };

    auto car_start = [&]()
    {
        car = car_item->create_sprite(0, 0);
        car->set_bg_priority(player.bg_priority());
        car_x = car_cells[0].x() * TILE;
        car_y = car_cells[0].y() * TILE;
        int v = 0;

        if(car_cells.size() > 1)
        {
            int dx = car_cells[1].x() - car_cells[0].x(), dy = car_cells[1].y() - car_cells[0].y();
            v = dx < 0 ? 2 : dx > 0 ? 3 : dy < 0 ? 1 : 0;
        }

        car_set_view(v);
    };

    // Fletcher walks these steps (scriptWalk), his partner behind him
    auto script_walk = [&](const int* dirs, int count)
    {
        for(int s = 0; s < count; ++s)
        {
            facing = dirs[s];

            if(partner)
            {
                partner->follow(tx, ty, WALK_FRAMES, false);
            }

            from_x = tx * TILE;
            from_y = ty * TILE;
            tx += DIR_DX[facing];
            ty += DIR_DY[facing];
            step_frames = WALK_FRAMES;

            for(step_frame = 1; step_frame <= WALK_FRAMES; ++step_frame)
            {
                px = from_x + (tx * TILE - from_x) * step_frame / WALK_FRAMES;
                py = from_y + (ty * TILE - from_y) * step_frame / WALK_FRAMES;
                anim_clock += 2;

                if(anim_clock >= ANIM_HALF_FRAMES)
                {
                    anim_clock -= ANIM_HALF_FRAMES;
                    anim_step = (anim_step + 1) % 4;
                }

                car_frame(true);
            }

            step_frames = 0;
        }

        anim_step = 0;
    };

    // ridePickup: Mom's car comes to him along the road (the nearest spot of road he can walk right up beside,
    // reached from off screen), honks, he walks over and climbs in, and it drives off out of sight. false: no
    // spot for it (then she just pulls up out front, in words)
    auto ride_pickup = [&]() -> bool
    {
        if(! world)
        {
            return false;
        }

        // walkMap: where he can walk within 8 steps, and the way he came
        constexpr int R = 8, N = 2 * R + 1;
        int8_t dist[N][N], came[N][N];

        for(int y = 0; y < N; ++y)
        {
            for(int x = 0; x < N; ++x)
            {
                dist[y][x] = -1;
            }
        }

        int queue[N * N], head = 0, tail = 0;
        dist[R][R] = 0;
        queue[tail++] = R * N + R;

        while(head < tail)
        {
            int c = queue[head++], cx = c % N, cy = c / N;

            if(dist[cy][cx] >= R)
            {
                continue;
            }

            for(int d = 0; d < 4; ++d)
            {
                int nx = cx + DIR_DX[d], ny = cy + DIR_DY[d], wx = tx - R + nx, wy = ty - R + ny;

                if(nx < 0 || ny < 0 || nx >= N || ny >= N || dist[ny][nx] >= 0 || world->blocked(wx, wy) ||
                   trainers::at(wx, wy) >= 0 || door_room(wx, wy) >= 0 || parked_at(wx, wy))
                {
                    continue;
                }

                dist[ny][nx] = int8_t(dist[cy][cx] + 1);
                came[ny][nx] = int8_t(d);
                queue[tail++] = ny * N + nx;
            }
        }

        int bx = 0, by = 0, ax = 0, ay = 0, best_n = -1;

        for(int y = ty - 5; y <= ty + 4; ++y)
        {
            for(int x = tx - 6; x <= tx + 5; ++x)
            {
                if((tx >= x && tx <= x + 1 && ty >= y && ty <= y + 1) || ! car_fits(x, y))
                {
                    continue;
                }

                const int beside[8][2] = { { x - 1, y }, { x - 1, y + 1 }, { x + 2, y }, { x + 2, y + 1 }, { x, y - 1 },
                                           { x + 1, y - 1 }, { x, y + 2 }, { x + 1, y + 2 } };

                for(const auto& b : beside)
                {
                    int gx = b[0] - tx + R, gy = b[1] - ty + R;

                    if(gx < 0 || gy < 0 || gx >= N || gy >= N || dist[gy][gx] < 0 || (best_n >= 0 && dist[gy][gx] >= best_n))
                    {
                        continue;
                    }

                    // his walk can't cut through where the car will be
                    bool through = false;

                    for(int kx = gx, ky = gy; ; )
                    {
                        int wx = tx - R + kx, wy = ty - R + ky;
                        through |= wx >= x && wx <= x + 1 && wy >= y && wy <= y + 1;

                        if(! dist[ky][kx])
                        {
                            break;
                        }

                        int d = came[ky][kx];
                        kx -= DIR_DX[d];
                        ky -= DIR_DY[d];
                    }

                    if(! through)
                    {
                        best_n = dist[gy][gx];
                        bx = x;
                        by = y;
                        ax = b[0];
                        ay = b[1];
                    }
                }
            }
        }

        int view_x = bn::clamp(px + cam_dx + TILE / 2 - 120, 0, WORLD_W - 240), view_y = bn::clamp(py + cam_dy + TILE / 2 - 80, 0, WORLD_H - 160);

        if(best_n < 0 || ! road_out(bx, by, -1, view_x, view_y))
        {
            return false;
        }

        car_out = true;   // she took the car out of the driveway
        reverse_cells();  // (in from off screen)
        car_start();
        car_drive(6, true);

        // honk: BEEP BEEP! over the car, floating up
        {
            bn::sprite_text_generator gen(fonts::FONT_SMALL);
            gen.set_center_alignment();
            gen.set_bg_priority(0);
            honk_y = car_y - 8;
            gen.generate(-view_x + car_x + 16 - 120, -view_y + honk_y - 80, "BEEP BEEP!", honk);
            sound::play(sound::fx::SFX_BEEP);

            for(int f = 0; f < 42; ++f)
            {
                honk_y = car_y - 8 - f * 6 / 42;
                car_frame(false);
            }

            honk.clear();
        }

        // he walks over (walkPath) and faces the car
        int steps[16], count = 0;

        for(int kx = ax - tx + R, ky = ay - ty + R; dist[ky][kx] > 0 && count < 16; )
        {
            int d = came[ky][kx];
            steps[count++] = d;
            kx -= DIR_DX[d];
            ky -= DIR_DY[d];
        }

        for(int i = 0, j = count - 1; i < j; ++i, --j)
        {
            bn::swap(steps[i], steps[j]);
        }

        script_walk(steps, count);
        facing = ax < bx ? RIGHT : ax > bx + 1 ? LEFT : ay < by ? DOWN : UP;

        // in he goes (and his partner)
        for(int f = 0; f < 18; ++f)
        {
            car_frame(false);
        }

        player.set_visible(false);

        if(partner)
        {
            partner->hidden = true;
        }

        for(int f = 0; f < 15; ++f)
        {
            car_frame(false);
        }

        // off along the road until it's out of sight (boxed in: it just goes)
        int ahead = car_view == 1 ? UP : car_view == 0 ? DOWN : car_view == 2 ? LEFT : RIGHT;
        view_x = bn::clamp(px + cam_dx + TILE / 2 - 120, 0, WORLD_W - 240);
        view_y = bn::clamp(py + cam_dy + TILE / 2 - 80, 0, WORLD_H - 160);

        if(road_out(bx, by, ahead, view_x, view_y))
        {
            car_drive(6, false);
        }
        else
        {
            for(int f = 0; f < 36; ++f)
            {
                car_frame(false);
            }
        }

        car.reset();

        if(lights)
        {
            lights->set_beams(0);
        }
        return true;
    };

    // rideDrive / rideIntoDriveway: home again. The view frames the street and the garage; Mom comes along the
    // road from off screen to the driveway's mouth, turns in, eases up the driveway and parks in front of the
    // garage. Fletcher hops out beside the car and walks in the front door. (He's already at his stop, unseen.)
    auto ride_drop_off = [&]()
    {
        // HOME_DRIVE.path backwards: from the street end of the driveway to the garage
        constexpr int DRIVE[12][2] = { { 162, 290 }, { 161, 290 }, { 160, 290 }, { 159, 290 }, { 158, 290 }, { 157, 290 },
                                       { 156, 290 }, { 155, 290 }, { 154, 290 }, { 153, 290 }, { 152, 290 }, { 152, 289 } };
        constexpr int MOUTH_X = 163, MOUTH_Y = 290;
        int cam_x = ((MOUTH_X + 1) + (PARK_X + 1)) * TILE / 2, cam_y = PARK_Y * TILE + TILE / 2;
        cam_x = bn::clamp(cam_x, 120, WORLD_W - 120);
        cam_y = bn::clamp(cam_y, 80, WORLD_H - 80);
        int stop_x = tx, stop_y = ty;
        px = cam_x - TILE / 2;
        py = cam_y - TILE / 2;

        // where he gets out: an open tile beside the car with the shortest walk to the door
        auto car_here = [&](int x, int y)
        {
            return x >= PARK_X && x <= PARK_X + 1 && y >= PARK_Y && y <= PARK_Y + 1;
        };
        constexpr int R = 8, N = 2 * R + 1;
        int walk[24], walk_count = -1;
        const int SPOTS[6][2] = { { PARK_X + 2, PARK_Y + 1 }, { PARK_X + 2, PARK_Y }, { PARK_X, PARK_Y + 2 }, { PARK_X + 1, PARK_Y + 2 },
                                  { PARK_X - 1, PARK_Y + 1 }, { PARK_X - 1, PARK_Y } };

        for(const auto& sp : SPOTS)
        {
            if(world->blocked(sp[0], sp[1]) || car_here(sp[0], sp[1]))
            {
                continue;
            }

            // pathTo: the shortest way from the spot to the door, around the car
            int8_t seen[N][N];

            for(int y = 0; y < N; ++y)
            {
                for(int x = 0; x < N; ++x)
                {
                    seen[y][x] = -1;
                }
            }

            int queue[N * N], head = 0, tail = 0, ox = sp[0] - R, oy = sp[1] - R;
            seen[R][R] = 4;
            queue[tail++] = R * N + R;
            int goal = -1;

            while(head < tail && goal < 0)
            {
                int c = queue[head++], cx = c % N, cy = c / N;

                if(ox + cx == home_door_x && oy + cy == home_door_y)
                {
                    goal = c;
                    break;
                }

                for(int d = 0; d < 4; ++d)
                {
                    int nx = cx + DIR_DX[d], ny = cy + DIR_DY[d], wx = ox + nx, wy = oy + ny;
                    bool door = wx == home_door_x && wy == home_door_y;

                    if(nx < 0 || ny < 0 || nx >= N || ny >= N || seen[ny][nx] >= 0 || car_here(wx, wy) ||
                       (! door && world->blocked(wx, wy)))
                    {
                        continue;
                    }

                    seen[ny][nx] = int8_t(d);
                    queue[tail++] = ny * N + nx;
                }
            }

            if(goal < 0)
            {
                continue;
            }

            int path[24], n = 0;

            for(int c = goal; seen[c / N][c % N] != 4 && n < 24; )
            {
                int d = seen[c / N][c % N];
                path[n++] = d;
                c -= DIR_DY[d] * N + DIR_DX[d];
            }

            if(walk_count < 0 || n < walk_count)
            {
                walk_count = n;
                stop_x = sp[0];
                stop_y = sp[1];

                for(int i = 0; i < n; ++i)
                {
                    walk[i] = path[n - 1 - i];
                }
            }
        }

        if(walk_count < 0 || ! road_out(MOUTH_X, MOUTH_Y, UP, cam_x - 120, cam_y - 80))
        {
            // (no way in: straight to the door)
            car_out = false;
            px = tx * TILE;
            py = ty * TILE;
            player.set_visible(true);
            return false;
        }

        // along the road to the driveway, then slower up the driveway, easing to a stop at the garage
        reverse_cells();
        car_start();

        for(int f = FADE_FRAMES - 1; f >= 0; --f)
        {
            set_fade(f);
            car_frame(false);
        }

        car_drive(7, false);
        car_cells.clear();
        car_cells.push_back(bn::point(MOUTH_X, MOUTH_Y));

        for(const auto& c : DRIVE)
        {
            car_cells.push_back(bn::point(c[0], c[1]));
        }

        car_drive(9, true);

        for(int f = 0; f < 15; ++f)
        {
            car_frame(false);
        }

        // parked (lights off): the family car is back in the driveway
        car.reset();

        if(lights)
        {
            lights->set_beams(0);
        }
        car_out = false;

        // the view pans back to him, he hops out beside the car, and walks in the front door
        tx = stop_x;
        ty = stop_y;
        facing = walk_count ? walk[0] : UP;

        if(partner)
        {
            partner.reset();
            partner.emplace(game.partner, tx, ty, facing, true);   // in the car with him: out after his first step
        }

        int from_px = px, from_py = py;

        for(int f = 1; f <= 27; ++f)
        {
            int k = f * 1000 / 27;
            k = k < 500 ? 2 * k * k / 1000 : 1000 - 2 * (1000 - k) * (1000 - k) / 1000;   // Sine.easeInOut, about
            px = from_px + (tx * TILE - from_px) * k / 1000;
            py = from_py + (ty * TILE - from_py) * k / 1000;
            car_frame(false);
        }

        px = tx * TILE;
        py = ty * TILE;
        player.set_visible(true);

        for(int f = 0; f < 27; ++f)
        {
            car_frame(false);
        }

        script_walk(walk, walk_count);
        sound::play(sound::fx::SFX_DOOR);
        door_x = home_door_x;
        door_y = home_door_y;
        go_room = room_info::HOME1;
        go_x = room_info::ROOMS[room_info::HOME1].mat_x;
        go_y = room_info::ROOMS[room_info::HOME1].mat_y;
        go_facing = UP;
        fade_step = 1;
        return true;
    };

    // residentTalk: a neighbor at home (heals, gives, sells, trades, tells stories, or chats)
    auto resident_talk = [&](int ri)
    {
        const resident_data::resident& r = resident_data::RESIDENTS[ri];
        constexpr int MAX_LINES = 12;

        auto wait_talk = [&]()
        {
            while(talk.open())
            {
                still_frame();
            }
        };

        // the resident says these lines (plus a few more), maybe as a YES / NO question
        auto speak = [&](const resident_data::lines* first, const resident_data::lines* second,
                         const bn::string_view* more, int more_count, bool ask)
        {
            bn::string_view v[MAX_LINES];
            int count = 0;

            for(const resident_data::lines* ls : { first, second })
            {
                for(int i = 0; ls && i < ls->count && count < MAX_LINES; ++i)
                {
                    v[count++] = ls->line[i];
                }
            }

            for(int i = 0; i < more_count && count < MAX_LINES; ++i)
            {
                v[count++] = more[i];
            }

            talk.set_speaker(r.face, r.tag);
            talk.say_views(v, count, ask);
            wait_talk();
            return talk.answer();
        };
        auto speak_one = [&](const bn::string_view& a, const bn::string_view& b = bn::string_view())
        {
            bn::string_view v[2] = { a, b };
            speak(nullptr, nullptr, v, b.empty() ? 1 : 2, false);
        };
        auto narrate = [&](const bn::string_view& a, const bn::string_view& b = bn::string_view())
        {
            bn::string_view v[2] = { a, b };
            talk.say_views(v, b.empty() ? 1 : 2);
            wait_talk();
        };
        auto give = [&](const resident_data::item_count* items)
        {
            for(int i = 0; i < 2; ++i)
            {
                game.bag[items[i].item] += items[i].count;
            }
        };

        game.res_n[ri] = uint8_t(bn::min(int(game.res_n[ri]) + 1, 255));
        int visit = game.res_n[ri];

        switch(r.role)
        {
        case resident_data::HEAL:
        {
            bool hurt = false;

            for(critter& m : game.party)
            {
                hurt |= heal_critter(m);
            }

            save_due = true;
            bn::string_view dark = "It's dark out! Hurry home to your mama, now.";
            speak(hurt ? &r.sets[0] : &r.sets[1], nullptr, &dark, hurt && is_night() ? 1 : 0, false);
            break;
        }
        case resident_data::GIFT:
            if((r.flags & 2) ? game.res_done[ri] : game.res_day[ri] == game.day)
            {
                speak(&r.sets[1], nullptr, nullptr, 0, false);
            }
            else
            {
                speak(&r.sets[0], nullptr, nullptr, 0, false);
                give(r.items[0]);
                game.res_day[ri] = int16_t(game.day);
                game.res_done[ri] = 1;
                save_due = true;
                narrate(r.got);
            }
            break;
        case resident_data::SHOP:
            if((r.flags & 1) && game.res_day[ri] == game.day)
            {
                speak(&r.sets[3], nullptr, nullptr, 0, false);
            }
            else
            {
                int deal = (game.day + r.id_length) % 2;
                const resident_data::lines& pitch = r.sets[4 + deal];   // its pitch, "paid", "got"
                bn::string<48> have = "You have $";
                have += bn::to_string<8>(game.money);
                have += ". Want to buy it?";
                bn::string_view more[2] = { pitch.line[0], have };

                if(speak(visit == 1 ? &r.sets[0] : nullptr, nullptr, more, 2, true))
                {
                    if(game.money < r.price[deal])
                    {
                        speak_one("Oh no! You don't have enough money.", "Win some battles and come back!");
                    }
                    else
                    {
                        game.money -= r.price[deal];
                        give(r.items[deal]);
                        game.res_day[ri] = int16_t(game.day);
                        save_due = true;
                        narrate(pitch.line[1], pitch.line[2]);
                        speak(&r.sets[1], nullptr, nullptr, 0, false);
                    }
                }
                else
                {
                    speak(&r.sets[2], nullptr, nullptr, 0, false);
                }
            }
            break;
        case resident_data::TRADE:
        {
            // residentTrade
            if(game.res_done[ri])
            {
                speak(&r.sets[1], nullptr, nullptr, 0, false);
                break;
            }

            int at = -1;

            for(int i = 0; i < game.party.size() && at < 0; ++i)
            {
                at = game.party[i].species == r.want ? i : -1;
            }

            if(at < 0)
            {
                bool boxed = false;

                for(const critter& m : game.box)
                {
                    boxed |= m.species == r.want;
                }

                bn::string<96> offer = "If you bring me a ";
                offer += r.want_name;
                offer += ", I'll trade you my ";
                offer += r.give_name;
                offer += '!';
                bn::string_view more[2] = { offer, boxed ? "You have one in your CRITTER BOX? Put it on your team and come back!"
                                                         : "Catch one and come back, okay?" };
                talk.set_card(r.give);   // (the one on offer)
                speak(&r.sets[0], nullptr, more, 2, false);
                break;
            }

            const critter mine = game.party[at];
            bn::string<120> q = "Whoa, you have a ";
            q += r.want_name;
            q += "! Will you trade your Lv ";
            q += bn::to_string<4>(mine.level);
            q += ' ';
            q += r.want_name;
            q += " for my ";
            q += r.give_name;
            q += '?';
            bn::string_view more[1] = { q };
            talk.set_card(r.give);

            if(speak(&r.sets[0], nullptr, more, 1, true))
            {
                game.party[at] = make_critter(r.give, mine.level);
                mark_caught(r.give);
                game.res_done[ri] = 1;
                save_due = true;
                bn::string<64> a = "Fletcher sent ";
                a += r.want_name;
                a += " to ";
                a += r.name;
                a += '.';
                bn::string<64> b = r.name;
                b += " sent ";
                b += r.give_name;
                b += " to Fletcher!";
                talk.set_card(r.give, game.party[at].phase);
                narrate(a, b);
                bn::string<48> c = r.give_name;
                c += " joined your team!";
                talk.set_card(r.give, game.party[at].phase);
                narrate(c);
                speak_one("Yay! Thank you! Take good care of my old buddy, okay?");
            }
            else
            {
                speak_one("Aw, okay. If you change your mind, I'll be right here.");
            }
            break;
        }
        case resident_data::STORY:
        {
            const resident_data::lines& tale = r.sets[game.res_told[ri] % r.set_count];

            bn::string_view hello = visit == 1 ? "Oh, hello there! Want to hear a story?" : "Back again? Want to hear another story?";

            if(speak(nullptr, nullptr, &hello, 1, true))
            {
                game.res_told[ri] = uint8_t(bn::min(int(game.res_told[ri]) + 1, 255));
                save_due = true;
                speak(&tale, nullptr, nullptr, 0, false);
            }
            else
            {
                speak_one("Oh. Well, maybe next time. I have LOTS of stories.");
            }
            break;
        }
        default:
            speak(&r.sets[(visit - 1) % r.set_count], nullptr, nullptr, 0, false);
            break;
        }
    };

    auto eagle_talk = [&]()
    {
        bool seen = game.seen & (uint64_t(1) << mon_data::SP_LIBERTALON);
        const char* name = seen ? "LIBERTALON" : "The giant eagle";
        bool standing = false;

        for(const critter& m : game.party)
        {
            standing |= m.hp > 0;
        }

        bn::string<80> first(name);

        if(! standing)
        {
            first.append(" stares at Fletcher with sharp yellow eyes.");
            bn::string_view lines[2] = { first, "Your critters are too tired to battle. Rest up and come back!" };
            talk.say_views(lines, 2);

            while(talk.open())
            {
                still_frame();
            }

            return;
        }

        first.append(" spreads its huge wings.");
        bn::string_view lines[2] = { first, "SCREEEEE!" };
        talk.say_views(lines, 2);

        while(talk.open())
        {
            still_frame();
        }

        battle_setup setup;
        setup.backdrop = backdrop_at(tx, ty);
        setup.foe = make_critter(mon_data::SP_LIBERTALON, 50);
        encounter(setup);
        game.eagle_gone = game.day;   // (unless it's caught: then it's gone for good)

        if(game.whiteout)
        {
            return;
        }

        eagle_sprite.reset();
        zap_sprite.reset();
        family_car.reset();
        fade_in_now();

        if(eagle_caught())
        {
            const char* yes[2] = { "I did it! I caught LIBERTALON!", "Wait till Delaney sees this!" };
            say_and_wait(yes, 2);
        }
        else
        {
            const char* gone[2] = { "LIBERTALON flew up, up, up into the sky...", "Maybe it will come back tomorrow morning." };
            say_and_wait(gone, 2);
        }

        save_due = true;
    };

    // trainerTalk: after a win they chat (a rematch tomorrow); before, they battle
    auto trainer_talk = [&](int index)
    {
        const trainer_data::trainer& t = trainer_data::TRAINERS[index];
        speaking talking{ cur_speaker };
        cur_speaker = faces::of(t.id);
        trainers::face(index, OPPOSITE[facing]);
        int beaten = game.trainer_day[index];
        bool standing = false;

        for(const critter& m : game.party)
        {
            standing |= m.hp > 0;
        }

        // a story moment lost to a power cut (the save before it had the win, not what came after): play it now
        if(beaten >= 0 && bn::string_view(t.id) == "ike" && ! (game.thorn_code & 8) && ! thorn_gate_open())
        {
            ike_digit_due = true;
            return;
        }

        if(beaten >= 0 && bn::string_view(t.id) == "iona" && ! game.bag[mon_data::IT_LAP_CARD])
        {
            lap_card_due = true;
            return;
        }

        if(t.boss)
        {
            // bossTalk: their after lines once beaten, notYet before the mini-boss is, else the battle
            if(beaten >= 0 && bn::string_view(t.id) == "ike" && (game.thorn_code & 8))
            {
                const char* lines[2] = { "The last number of the code is 3. Don't tell anybody I told you!", "The keypad is on the hedge, right by the gate." };
                say_and_wait(lines, thorn_gate_open() ? 1 : 2);
            }
            else if(beaten >= 0 && game.game_done && eagle_boss(t.id) >= 0)
            {
                int e = eagle_boss(t.id);

                if(game.rematch_day[e] == game.day)
                {
                    const char* lines[2] = { "That was a great battle! Let's battle again tomorrow.", "Good luck finding the mystery critter!" };
                    say_and_wait(lines, (game.eagle_clues & (1 << e)) && ! eagle_caught() ? 2 : 1);
                }
                else if(! standing)
                {
                    const char* line = "Your critters look worn out! Rest up first, then we'll have a rematch.";
                    say_and_wait(&line, 1);
                }
                else
                {
                    const char* intro[2] = { "Fletcher! You're back!", "I've been training every day. Let's have a rematch!" };
                    say_and_wait(intro, 2);
                    trainer_battle(index, true);

                    if(! game.whiteout)
                    {
                        fade_in_now();
                        rematch_won(index, e);
                    }
                }
            }
            else if(beaten >= 0)
            {
                bool later = trainers::later(index);
                say_and_wait(later ? t.later_after : t.after, later ? t.later_after_count : t.after_count);
            }
            else if(! trainers::boss_ready(index))
            {
                if(t.needs == -3)
                {
                    // remyCleanup: Iona first, then he needs help cleaning up the field (Coach Rhea's rule)
                    constexpr int N = world_info::GEAR_COUNT;

                    if(! trainers::boss_beaten("iona"))
                    {
                        const char* lines[3] = { "Bonk! ...Bonk! Hey, Fletcher! I'm working on my shots.", "Did you see Iona? She's running laps on the track.",
                                                 "She gets mad if people skip her. Battle her first, then come back!" };
                        say_and_wait(lines, 3);
                    }
                    else if(! game.cleanup_open)
                    {
                        game.cleanup_open = true;
                        save_due = true;
                        bn::string<96> last("Can you help? Pick up every ball and cone. There are ");
                        last.append(bn::to_string<4>(N));
                        last.append(" in all. Then we'll battle!");
                        const char* lines[4] = { "Hey, Fletcher! You beat Iona? Cool! I want to battle you too.", "But Coach Rhea says no battles until the field is clean.",
                                                 "The wild critters knocked the balls and cones all over the place! Some balls even got kicked OUT of the field.",
                                                 last.c_str() };
                        say_and_wait(lines, 4);
                    }
                    else
                    {
                        int got = __builtin_popcount(game.cleanup);
                        bn::string<64> first("You found ");
                        first.append(bn::to_string<4>(got));
                        first.append(" of ");
                        first.append(bn::to_string<4>(N));
                        first.append(". Just ");
                        first.append(bn::to_string<4>(N - got));
                        first.append(" more!");
                        const char* lines[2] = { first.c_str(), N - got <= 3
                                ? "The critters kicked some balls really far. Look outside the fence, by the bleachers and past the parking lot!"
                                : "Look all over the field. And check outside the fence too!" };
                        say_and_wait(lines, 2);
                    }
                }
                else if((t.needs == -2 || t.needs == -4) && t.not_yet_count)
                {
                    // Miss Greta counts your birdhouses, Old Conrad his lanterns: the last line has the count in it
                    bn::string<120> last;
                    bn::string_view src(t.not_yet[t.not_yet_count - 1]);

                    for(int i = 0; i < src.size(); ++i)
                    {
                        if(src[i] == '%' && i + 1 < src.size() && src[i + 1] == 'd')
                        {
                            last.push_back(char('0' + (t.needs == -4 ? __builtin_popcount(game.lanterns) : birdhouse_count())));
                            ++i;
                        }
                        else
                        {
                            last.push_back(src[i]);
                        }
                    }

                    const char* lines[8];
                    int n = 0;

                    for(int i = 0; i + 1 < t.not_yet_count && n < 7; ++i)
                    {
                        lines[n++] = t.not_yet[i];
                    }

                    lines[n++] = last.c_str();
                    say_and_wait(lines, n);
                }
                else
                {
                    say_and_wait(t.not_yet, t.not_yet_count);
                }
            }
            else if(! standing)
            {
                const char* line = "Your critters look worn out! Rest up first, then come battle me.";
                say_and_wait(&line, 1);
            }
            else
            {
                say_and_wait(t.intro, t.intro_count);
                trainer_battle(index);

                if(bn::string_view(t.id) == "iona" && game.trainer_day[index] >= 0 && ! game.bag[mon_data::IT_LAP_CARD])
                {
                    lap_card_due = true;   // once the screen is back
                }

                if(bn::string_view(t.id) == "ike" && game.trainer_day[index] >= 0)
                {
                    ike_digit_due = true;   // once the screen is back
                }


                if(game.trainer_day[index] >= 0 && t.badge >= 0)
                {
                    boss_won = index;   // once the screen is back: the badge, then home to tell Dad
                }
            }

            return;
        }

        // (any day she's been beaten while the code's second number is still missing, not only the day of the win:
        // she's a route trainer, often beaten long before Mr. Thornton's gate)
        if(beaten >= 0 && bn::string_view(t.id) == "lulu" && game.zone >= 8 &&
           (beaten >= game.day || (! thorn_gate_open() && ! (game.thorn_code & 2))))
        {
            // tinaDigit: her dog watched the guard punch in the code
            if(thorn_gate_open())
            {
                const char* first = "My dog stopped barking! The red car is quiet now. Thank you!";
                say_and_wait(&first, 1);
            }
            else
            {
                const char* dog[4] = { "Are you trying to get into Mr. Thornton's house? The gate has a secret code.", "My dog watched the guard punch it in once.",
                                       "Then he barked SIX times. Woof woof woof woof woof woof!", "I bet the second number is 6!" };
                say_and_wait(dog, 4);
                bn::string<64> learned[2];
                int n = learn_digit(1, learned);
                bn::string_view lines[2] = { learned[0], learned[1] };
                talk.say_views(lines, n);

                while(talk.open())
                {
                    still_frame();
                }

                save_due = true;
            }
        }

        if(beaten >= 0 && beaten >= game.day)
        {
            const char* lines[8];
            int n = 0;

            for(int i = 0; i < t.after_count && n < 7; ++i)
            {
                lines[n++] = t.after[i];
            }

            lines[n++] = "Come back tomorrow for a rematch!";
            say_and_wait(lines, n);
        }
        else if(! standing)
        {
            const char* line = "Your critters look worn out! Go rest up, then come battle me.";
            say_and_wait(&line, 1);
        }
        else if(beaten < 0)
        {
            say_and_wait(t.intro, t.intro_count);
            trainer_battle(index);
        }
        else
        {
            constexpr const char* AGAIN[2] = { "Hey, it's you again!", "I've been training since our last battle. Rematch!" };
            say_and_wait(AGAIN, 2);
            trainer_battle(index);
        }
    };

    // the start menu (menu.js): its full-screen pages need the world put away, and back again after
    struct saved_person
    {
        int id, tx, ty, facing;
        bool wander;
    };

    bn::vector<saved_person, 8> saved_people;
    bn::vector<int, 9> saved_pets;   // species, tx, ty for each
    int saved_room = -1;
    int saved_partner[5] = { -1, 0, 0, 0, 0 };   // species, tx, ty, facing, hidden

    auto put_away = [&]()
    {
        trainers::hide();
        saved_people.clear();

        for(const person& n : home.people)
        {
            saved_people.push_back({ n.id, n.tx, n.ty, n.facing, n.wander });
        }

        saved_room = room ? room->index() : -1;
        saved_partner[0] = -1;

        if(partner)
        {
            saved_partner[0] = partner->species;
            saved_partner[1] = partner->tx;
            saved_partner[2] = partner->ty;
            saved_partner[3] = partner->facing;
            saved_partner[4] = partner->hidden;
        }

        saved_pets.clear();

        for(const house_pet& a : home.pets)
        {
            saved_pets.push_back(a.species);
            saved_pets.push_back(a.tx);
            saved_pets.push_back(a.ty);
        }

        home.pets.clear();
        grass.reset();
        glints.reset();
        lights.reset();
        del_out.reset();
        ray_sprite.reset();
        gate_sprites.clear();
        eagle_sprite.reset();
        zap_sprite.reset();
        family_car.reset();
        banner.hide();
        world.reset();
        room.reset();
        partner.reset();
        home.people.clear();
        player.set_visible(false);
        bn::sprite_palette_ptr look = player.palette();
        look.set_fade(bn::color(), 0);   // the trainer card's Fletcher shares this palette: no night tint
    };

    auto bring_back = [&]()
    {
        if(saved_room >= 0)
        {
            room.emplace(saved_room);

            for(const saved_person& n : saved_people)
            {
                home.people.push_back(person(n.id, person_item(n.id), n.tx, n.ty, n.facing, n.wander));
            }

            for(int i = 0; i + 2 < saved_pets.size(); i += 3)
            {
                home.pets.push_back(house_pet(saved_pets[i], saved_pets[i + 1], saved_pets[i + 2]));
            }
        }
        else
        {
            world.emplace();
            dress_world(*world);
            grass.emplace();
            glints.emplace();
            lights.emplace();
        }

        if(saved_partner[0] >= 0)
        {
            partner.emplace(saved_partner[0], saved_partner[1], saved_partner[2], saved_partner[3], saved_partner[4] != 0);
        }

        player.set_visible(true);
        draw_scene(false);
    };

    auto save_here = [&]()
    {
        save::place here;
        here.room = room ? room->index() : saved_room;
        here.x = tx;
        here.y = ty;
        here.facing = facing;
        here.door_x = door_x;
        here.door_y = door_y;
        save::write(here);
    };

    // the screen goes dark while Dad works in the shop (ZONE_REPORTS: fadeStep out, "Bang! Clank!", fadeStep in)
    auto shop_dark = [&]()
    {
        for(int f = 1; f <= FADE_FRAMES; ++f)
        {
            set_fade(f);
            draw_scene(false);
            input::set_busy(true);
            sound::update();
            bn::core::update();
            input::update();
        }

        put_away();
        set_fade(0);
        const char* line = "Bang! Clank! Whirrr...";
        talk.say(&line, 1);

        while(talk.open())
        {
            talk.update();
            input::set_busy(true);
            sound::update();
            bn::core::update();
            input::update();
        }

        set_fade(FADE_FRAMES);
        bring_back();

        for(int f = FADE_FRAMES; f >= 0; --f)
        {
            set_fade(f);
            draw_scene(false);
            input::set_busy(true);
            sound::update();
            bn::core::update();
            input::update();
        }
    };

    // sleepUntilMorning: the screen goes dark, morning comes (the next day, unless it's still before 6 AM), and
    // the team is rested
    auto sleep_scene = [&]()
    {
        for(int f = 1; f <= FADE_FRAMES; ++f)
        {
            set_fade(f);
            draw_scene(false);
            input::set_busy(true);
            sound::update();
            bn::core::update();
            input::update();
        }

        if(game.clock >= 6 * 60)
        {
            ++game.day;
        }

        game.clock = 7 * 60;
        game.clock_frames = 0;
        rival_train();   // Delaney trains too, every night

        for(critter& m : game.party)
        {
            heal_critter(m);
        }

        save_here();

        for(int f = FADE_FRAMES; f >= 0; --f)
        {
            set_fade(f);
            draw_scene(false);
            input::set_busy(true);
            sound::update();
            bn::core::update();
            input::update();
        }

        story.say({ "You slept like a log!", "Good morning! Your team is fully rested." });
    };

    // maybeIncomingCall (the curfew calls so far): Mom at dusk, Mom after dark with a ride home, then Dad.
    // Checked once a game minute while he's standing around.
    int last_call_check = -1;

    // desmondTip: Desmond on the walkie, the zone's goal, then a type tip, by turns (his own calls, or the
    // WALKIE-TALKIE's USE in the bag)
    auto desmond_radio = [&](int now)
    {
        // Desmond radios a tip now and then (desmondTip): the zone's goal, then a type tip, by turns
        constexpr const char* TIPS[] = {
            "Electric moves can't touch Ground critters. Zero! Over.",
            "Water critters really hate Electric moves. Zap! Over.",
            "Flying critters don't care about Ground moves. They just fly over. Over!",
            "Bug moves are great against Grass critters. Over.",
            "Fire burns Bug critters. My Bumblebuzz stays away from Flint! Over.",
            "Chipdash is part Ground, so Electric moves can't touch it. Over.",
            "Sparkzip is super rare. It hides in the tall grass in the middle of Fawn. Over!",
            "If a move does nothing, try a different type! Over.",
            "Fighting critters hate Flying moves. Voltcaw is great against them! Over.",
            "Toadbrawl is part Water. Zap it with Electric moves! Over.",
            "Stiltbeak is part Flying. Zap it! Electric moves hit it super hard. Over!",
            "Dambit is part Ground, so Electric moves do nothing. Try Grass moves! Over.",
            "Glimmerwing is part Bug. Fire and Flying moves knock it right out of the sky! Over.",
            "Fighting moves are weak against Fairy critters. Puffdandy just giggles at them! Over.",
            "Diggleby is all Ground. Electric moves can't touch it, but Water and Grass moves can! Over.",
            "Wriggleworm is part Bug. Fire and Flying moves knock it silly! Over.",
            "Squawkjay is fast, but it's a Flying critter. Zap it with Electric moves! Over.",
            "Normal moves go right through Ghost critters. Like they're not even there! Over.",
            "Dark critters hate Fighting and Bug moves. Mantiskick is great in the Dark Forest! Over.",
            "Some night critters only come out after dark. Like Yipyote! Over.",
            "Canbandit is Steel AND Dark. Fighting moves hit it super, SUPER hard! Over.",
            "Don't zap Zapeel. It's part Electric! Ground and Grass moves work great. Over.",
            "Steel critters are tough, but Fire and Ground moves melt right through. Over!"
        };
        constexpr int TIP_COUNT = int(sizeof(TIPS) / sizeof(TIPS[0]));
        game.last_call_at = now;
        sound::play(sound::fx::SFX_STATIC);
        story.say({ "Kssht! It's Desmond on the walkie!" });
        story.speaker(faces::DESMOND);
        ++game.cam_tip;

        if(game.cam_tip % 2 == 1)
        {
            bn::string<300> goal(zone_goal());
            goal.append(" Over!");
            story.say({ "Kssht! Desmond here. Over.", goal });
        }
        else
        {
            story.say({ "Kssht! Desmond here with a tip. Over.", TIPS[(game.cam_tip / 2) % TIP_COUNT] });
        }

    };

    auto incoming_call = [&]()
    {
#ifdef TEST_NO_CALLS
        if(true)
        {
            return false;   // test builds: nobody calls
        }
#endif
        int now = game.day * 1440 + game.clock;

        if(! game.watch || now == last_call_check)
        {
            return false;
        }

        last_call_check = now;
        int c = game.clock, since = now - game.last_call_at;

        if(world && game.outside_min < 255)
        {
            ++game.outside_min;   // GAME.flags.outsideMin
        }

        int night_key = c < 5 * 60 ? game.day - 1 : game.day;
        bool outside = world.has_value();
        auto ring = [&](const char* who)
        {
            sound::play(sound::fx::SFX_RING);
            bn::string<32> calling(who);
            calling.append(" is calling!");
            story.say({ calling });
            story.speaker(faces::of(who[0] == 'M' ? "mom" : who[0] == 'D' ? "dad" : "delaney"));
            game.last_call_at = now;
        };

        bool waiting = game.finale == 1;   // Delaney is waiting in the back yard tonight: no curfew calls or brags

        if(outside && ! waiting && c >= 18 * 60 + 30 && c < 20 * 60 + 30 && game.mom_dusk != game.day)
        {
            game.mom_dusk = game.day;
            ring("Mom");
            story.say({ "Hi sweetie, it's Mom.", "It's getting dark out. Start heading home, okay?", "It's not safe to be out after dark!" });
            return true;
        }

        if(outside && ! waiting && (c >= 21 * 60 || c < 5 * 60) && game.mom_night != night_key && since >= 20)
        {
            game.mom_night = night_key;
            ring("Mom");
            int m = game.money;
            bn::string<120> ask("I can come get you. No money for gas? ...I'll come anyway. Want a ride?");

            if(m >= 200)
            {
                ask = "I can come pick you up, but gas isn't free, mister. It'll cost you $200. Want a ride?";
            }
            else if(m > 0)
            {
                ask = "I can come get you. It's $200 for gas... you only have $";
                ask.append(bn::to_string<8>(m));
                ask.append("? Fine, I'll take that. Want a ride?");
            }

            story.say({ "Fletcher! It's dark out! Where are you?", "Come home RIGHT NOW, mister. It's dangerous out there at night!", ask },
                      true);
            story.act(ACT_RIDE);
            return true;
        }

        if(since < 40)
        {
            return false;
        }

        if(outside && ! game.dad_welcome && game.outside_min >= 6)
        {
            game.dad_welcome = true;
            ring("Dad");
            story.say({ "Hey buddy, it's Dad! Testing, testing... looks like your watch works!",
                        "Quick tip: walk through tall grass to find wild critters.",
                        "Every one you see goes into your Field Guide. Have fun out there!" });
            return true;
        }

        if(game.first_wild && ! game.del_first && game.first_wild_at >= 0 && now - game.first_wild_at >= 15)
        {
            game.del_first = true;
            game.del_next = now + 150;
            ring("Delaney");
            story.say({ "Guess what! I just saw a wild critter! Ha, beat you!", "...Wait, you saw one too? Well, mine was cooler." });
            return true;
        }

        if(! game.del_challenge && game.rival >= 0 && (game.caught & ((uint64_t(1) << 33) - 1) & ~uint64_t(7)))
        {
            // caught a wild critter: she wants a battle, out front of the house
            game.del_challenge = true;
            game.del_waiting = true;
            ring("Delaney");
            story.say({ "Hey, slow-mo! I heard you caught a critter.", "Big deal. I'm standing in front of our house.",
                        "Come battle me, if you're not too scared!" });
            return true;
        }

        if(game.del_after_at >= 0 && now >= game.del_after_at)
        {
            // she calls about the battle you just had
            game.del_after_at = -1;
            ring("Delaney");
            bn::string<96> next(species_name(game.rival));
            next.append(" and I are gonna train SO hard. Next time, I'm gonna win!");

            if(game.del_last == 2)
            {
                story.say({ "Hey Fletcher! Remember when I BEAT you? Because I do!",
                            "I told Mom AND Dad. They said \"that's nice, honey.\" So it's official!" });
            }
            else
            {
                story.say({ "That battle was just practice, okay? I wasn't even trying.", next });
            }

            return true;
        }

        if(wild_seen() >= 3 && ! game.dad3)
        {
            game.dad3 = true;
            ring("Dad");
            bn::string<96> filling("Dad here! Your Field Guide is filling up. ");
            filling.append(bn::to_string<8>(wild_seen()));
            filling.append(" wild critters already!");
            story.say({ filling, dad_tip() });
            return true;
        }

        if(wild_seen() >= 6 && ! game.dad6)
        {
            game.dad6 = true;
            ring("Dad");
            bn::string<96> wow("Wow, ");
            wow.append(bn::to_string<8>(wild_seen()));
            wow.append(" different critters! You're turning into a real Critter Trainer.");
            story.say({ wow, "I bet there are even more out there. Keep exploring!" });
            return true;
        }

        if(outside && is_night() && game.mom_night == night_key && ! game.dad_night)
        {
            game.dad_night = true;
            ring("Dad");
            story.say({ "Dad here. Your mom's right, buddy. Time to come home.",
                        "...But between you and me, Glowbugs only come out at night. Shh!" });
            return true;
        }

        if(game.rival >= 0 && game.del_first && phase_for(game.rival, game.rival_level) > game.del_grown)
        {
            // rivalGrowCall: her partner just grew (and she's out front again for the next battle)
            game.del_grown = phase_for(game.rival, game.rival_level);

            if(game.del_challenge)
            {
                game.del_waiting = true;
            }

            ring("Delaney");
            bn::string<96> first, second, third;
            rival_grow_lines(first, second, third);
            story.say({ first, second, third });
            return true;
        }

        if(outside && game.bag[mon_data::IT_WALKIE] && now >= game.cam_next && rng.get_int(100) < 20)
        {
            desmond_radio(now);
            game.cam_next = now + 180 + rng.get_int(180);
            return true;
        }

        if(outside && ! waiting && game.del_first && now >= game.del_next && rng.get_int(100) < 25)
        {
            // a brag now and then (kenBrag), and she trains a bit
            ring("Delaney");
            bn::string<120> brag;

            if(game.game_done)
            {
                constexpr const char* NICE[4] = {
                    "Hi Fletcher! Dad and I are building a NEW critter whistle in the workshop. A super quiet one!",
                    "I'm Dad's research assistant now. I wrote down every critter I saw today. Want to compare Field Guides?",
                    "Mom and I got popsicles on girls' day. I saved you a grape one! ...I ate half of it. Sorry!",
                    "Thanks for not being mad. Well, only a LITTLE mad. You're a good big brother.",
                };
                int pick = rng.get_int(5);

                if(pick == 4)
                {
                    brag = species_name(game.rival);
                    brag.append(" says hi! We're training for fun now. Just for fun!");
                }
                else
                {
                    brag = NICE[pick];
                }
            }
            else
            {
                del_brag(brag);
                rival_train();
            }

            story.say({ brag });
            game.del_next = now + 120 + rng.get_int(120);
            return true;
        }

        return false;
    };

    // placeCall / callLines: Fletcher calls someone from the WATCH page
    auto place_call = [&](int who)
    {
        constexpr const char* NAMES[3] = { "Mom", "Dad", "Delaney" };
        sound::play(sound::fx::SFX_RING);
        bn::string<32> calling("Calling ");
        calling.append(NAMES[who]);
        calling.append("...");
        story.say({ calling });
        story.speaker(who == 0 ? faces::MOM : who == 1 ? faces::DAD : faces::DELANEY);
        game.last_call_at = game.day * 1440 + game.clock;
        bool at_home = room && (room->index() == room_info::HOME1 || room->index() == room_info::HOME2);

        if(who == 0)
        {
            if(at_home && room->index() == room_info::HOME1)
            {
                story.say({ "Fletcher, I'm right here in the kitchen! You don't need to call me, silly goose." });
            }
            else if(at_home && is_night())
            {
                story.say({ "You're home, sweetie. Good! Now get ready for bed." });
            }
            else if(is_night() && world)
            {
                int m = game.money;
                bn::string<120> ask("I can come get you. No money for gas? ...I'll come anyway. Want a ride?");

                if(m >= 200)
                {
                    ask = "I can come pick you up, but gas isn't free, mister. It'll cost you $200. Want a ride?";
                }
                else if(m > 0)
                {
                    ask = "I can come get you. It's $200 for gas... you only have $";
                    ask.append(bn::to_string<8>(m));
                    ask.append("? Fine, I'll take that. Want a ride?");
                }

                story.say({ "Fletcher! It's dark out! Where are you?", ask }, true);
                story.act(ACT_RIDE);
            }
            else if(is_night())
            {
                story.say({ "Fletcher! It's dark out! Come home right now, please!" });
            }
            else if(game.clock >= 18 * 60)
            {
                story.say({ "It's getting dark, sweetie. Start heading home, okay?" });
            }
            else
            {
                constexpr const char* HI[4] = { "Hi sweetie! Having fun out there?", "Don't forget to drink some water!",
                                                "If your team gets tired, come home and I'll patch them up.", "Be home before dark, okay? Love you!" };
                story.say({ HI[rng.get_int(4)] });
            }
        }
        else if(who == 1)
        {
            story.say({ "Hey buddy, Dad here!", dad_tip() });
        }
        else
        {
            bn::string<120> brag;

            if(game.game_done)
            {
                constexpr const char* NICE[4] = {
                    "Hi Fletcher! Dad and I are building a NEW critter whistle in the workshop. A super quiet one!",
                    "I'm Dad's research assistant now. I wrote down every critter I saw today. Want to compare Field Guides?",
                    "Mom and I got popsicles on girls' day. I saved you a grape one! ...I ate half of it. Sorry!",
                    "Thanks for not being mad. Well, only a LITTLE mad. You're a good big brother.",
                };
                brag = NICE[rng.get_int(4)];
            }
            else
            {
                del_brag(brag);
            }

            story.say({ brag });
        }
    };

    // Delaney runs off after her lines (she stays in view while she talks, then runs off toward
    // home): `dir` at running speed until she's off the screen, around anything in her way, then she's gone
    auto del_runs_off = [&](int dir)
    {
        for(int n = 0; del_out && n < 24; ++n)
        {
            int sx = del_out->px() - view_x_of(), sy = del_out->py() - view_y_of();

            if(sx < -2 * TILE || sx > 240 + TILE || sy < -2 * TILE || sy > 160 + TILE)
            {
                break;
            }

            int d = dir;
            constexpr int AROUND[4][2] = { { LEFT, RIGHT }, { LEFT, RIGHT }, { DOWN, UP }, { DOWN, UP } };   // (by dir)

            for(int k = -1; k < 2; ++k)
            {
                d = k < 0 ? dir : AROUND[dir][k];
                int nx = del_out->tx + DIR_DX[d], ny = del_out->ty + DIR_DY[d];

                if(! world->blocked(nx, ny) && ! (nx == tx && ny == ty) && trainers::at(nx, ny) < 0)
                {
                    break;
                }

                d = -1;
            }

            if(d < 0)
            {
                break;
            }

            del_out->step(d, RUN_FRAMES);

            do
            {
                del_out->update();
                still_frame();
            }
            while(del_out->moving());
        }

        del_exit = false;
    };

    auto go_home_to_report = [&](int zone)
    {
        game.report = zone;   // the house plays the report when he walks in
        game.biking = false;
        door_x = home_door_x;
        door_y = home_door_y;
        go_room = room_info::HOME1;
        go_x = 11;   // the web game says 10, which is inside the TV here: stand just below Dad instead
        go_y = 6;
        go_facing = UP;
        fade_step = 1;
    };

    // startRivalBattle: kind 0 out front of the house (her team grows with every battle), 1 at the park exit.
    // True if Fletcher won.
    auto party_standing = [&]()
    {
        for(const critter& m : game.party)
        {
            if(m.hp > 0)
            {
                return true;
            }
        }

        return false;
    };

    auto rival_battle = [&](int kind)
    {
        int lead = 5;

        for(const critter& m : game.party)
        {
            if(m.hp > 0)
            {
                lead = m.level;
                break;
            }
        }

        battle_setup setup;
        setup.trainer = trainer_data::DELANEY;
        setup.backdrop = backdrop_at(tx, ty);
        int n = 0, lvl;

        if(kind == 4)
        {
            // the finale in the back yard: her strongest team, one from each earlier team plus her grown partner
            setup.trainer = trainer_data::DELANEY_FINALE;
            lvl = bn::clamp(lead, 28, 32);
            game.rival_level = bn::max(game.rival_level, lvl);
            setup.team[n++] = make_critter(mon_data::SP_CHIPDASH, lvl - 2);
            setup.team[n++] = make_critter(mon_data::SP_GLIMMERWING, lvl - 2);
            setup.team[n++] = make_critter(mon_data::SP_SUNNYFIN, lvl - 1);
            setup.team[n++] = make_critter(mon_data::SP_FLITTERBAT, lvl - 1);
            setup.team[n++] = make_critter(mon_data::SP_BIRDMORE, lvl - 1);
            setup.team[n++] = make_critter(game.rival, lvl);
        }
        else if(kind == 3)
        {
            // battle 5 at the edge of the Dark Forest: nervous, and she has a Flitterbat (Lv 26-28)
            lvl = bn::clamp(lead - 1, 26, 28);
            game.rival_level = bn::max(game.rival_level, lvl);
            setup.team[n++] = make_critter(mon_data::SP_FLITTERBAT, lvl - 2);
            setup.team[n++] = make_critter(mon_data::SP_GLIMMERWING, lvl - 2);
            setup.team[n++] = make_critter(mon_data::SP_SUNNYFIN, lvl - 1);
            setup.team[n++] = make_critter(game.rival, lvl);
        }
        else if(kind == 2)
        {
            // battle 4 at the soccer field gate: her partner just grew into an Adult (Lv 24-26)
            lvl = bn::clamp(lead - 1, 24, 26);
            game.rival_level = bn::max(game.rival_level, lvl);
            setup.team[n++] = make_critter(mon_data::SP_CHIPDASH, lvl - 2);
            setup.team[n++] = make_critter(mon_data::SP_GLIMMERWING, lvl - 2);
            setup.team[n++] = make_critter(mon_data::SP_SUNNYFIN, lvl - 1);
            setup.team[n++] = make_critter(game.rival, lvl);
        }
        else if(kind == 1)
        {
            // battle 3: she's been training at the pond (Lv 14-18)
            lvl = bn::clamp(lead - 1, 14, 18);
            game.rival_level = bn::max(game.rival_level, lvl);
            setup.team[n++] = make_critter(mon_data::SP_SUNNYFIN, lvl - 2);
            setup.team[n++] = make_critter(mon_data::SP_CHIPDASH, lvl - 2);
            setup.team[n++] = make_critter(mon_data::SP_BIRDMORE, lvl - 1);
            setup.team[n++] = make_critter(game.rival, lvl);
        }
        else
        {
            lvl = bn::max(5, bn::min(game.rival_level, lead - 1));   // a fair fight for an 8-year-old
            setup.team[n++] = make_critter(game.rival, lvl);

            if(game.party.size() >= 2)
            {
                setup.team[n++] = make_critter(mon_data::SP_NUTZIP, bn::max(3, lvl - 2));
            }

            if(game.del_battles >= 1)
            {
                setup.team[n++] = make_critter(mon_data::SP_COTTONHOP, bn::max(3, lvl - 1));
            }

            if(game.del_battles >= 2)
            {
                setup.team[n++] = make_critter(mon_data::SP_BIRDMORE, bn::max(3, lvl - 1));
            }
        }

        setup.team_count = n;
        setup.foe = setup.team[0];
        anim_step = 0;
        anim_clock = 0;
        encounter(setup);
        bool won = ! game.whiteout;

        while(won && fade_step < 0)
        {
            // back from the battle: fade the yard in now, for her lines after
            ++fade_step;
            set_fade(-fade_step);
            still_frame();
        }

        rival_battle_over(won, lvl);   // win or lose, that's that: no rematch until her next challenge
        return won;
    };

    // Delaney out front of the house (Overworld.examine): her lines, then the battle
    auto delaney_out_talk = [&]()
    {
        del_out->face(OPPOSITE[facing]);
        del_facing = OPPOSITE[facing];

        speaking talking{ cur_speaker };
        cur_speaker = faces::DELANEY;

        if(game.game_done)
        {
            constexpr const char* HAPPY[4][2] = {
                { "Hi, Fletcher! I'm Dad's research assistant now. It's the BEST job.", "Today I counted twelve Cottonhops. Twelve!" },
                { "Mom and I are going to the craft store on Saturday. Just us girls!", nullptr },
                { "The critters still come to say hi. But I only use treats now. No whistle!", nullptr },
                { "Want to look for critters together later? I'll bring popsicles.", nullptr },
            };
            game.del_happy = (game.del_happy + 1) % 4;
            say_and_wait(HAPPY[game.del_happy], HAPPY[game.del_happy][1] ? 2 : 1);
            del_facing = DOWN;
            return;
        }
        bool standing = false;

        for(const critter& m : game.party)
        {
            standing |= m.hp > 0;
        }

        if(! standing)
        {
            const char* line = "Your team is too tired! Go see Mom first, slow-mo.";
            say_and_wait(&line, 1);
            return;
        }

        bn::string<64> second(species_name(game.rival));
        const char* first;

        if(! game.del_battles)
        {
            first = "Finally! I've been waiting FOREVER.";
            second.append(" and I are gonna beat you so bad!");
        }
        else if(game.del_last == 2)
        {
            first = "Back for more? This'll be quick.";
            second.append(" is ready to beat you AGAIN!");
        }
        else
        {
            first = "Round two! I've been training SO hard.";
            second.append(" and I are gonna win this time!");
        }

        const char* lines[2] = { first, second.c_str() };
        say_and_wait(lines, 2);
        rival_battle(0);
        del_facing = DOWN;
    };

    // conradCharm: Old Conrad's MOON CHARM
    auto conrad_charm = [&]()
    {
        const char* give[2] = { "Here. Take my MOON CHARM. My grandpa gave it to me.", "Night critters like it. They come out to say hi when you wear it." };
        say_and_wait(give, 2);
        game.bag[mon_data::IT_MOON_CHARM] = 1;
        sound::play(sound::fx::SFX_ITEM);
        const char* got[2] = { "Fletcher got the MOON CHARM!", "Night critters show up more often now. Even the shy ones peek out in the Dark Forest by day!" };
        say_and_wait(got, 2);
    };

    // bossWon: the badge, their closing words, then home to tell Dad (goHomeToReport)
    auto boss_won_scene = [&](int index)
    {
        const trainer_data::trainer& t = trainer_data::TRAINERS[index];
        game.badges |= 1 << t.badge;
        sound::jingle(audio_info::JINGLE_BADGE);
        bn::string<64> gave(t.name);
        gave.append(" gave Fletcher the ");
        gave.append(trainer_data::BADGES[t.badge]);
        gave.push_back('!');
        const char* line = gave.c_str();
        say_and_wait(&line, 1);

        if(t.closing_count)
        {
            say_and_wait(t.closing, t.closing_count);
        }

        if(bn::string_view(t.id) == "elodie")
        {
            // lenaDrawing: Lena's copy of the drawing (the Zone 5 clue). Fletcher wonders, then shakes it off.
            const char* lena[4] = { "Fletcher, wait! Look at this.", "This morning a girl was here at the playground, drawing a whistle.",
                                    "A shiny whistle on a long cord. She drew it over and over.",
                                    "She ran off and left it, so I made a copy for you. It looks like a clue!" };
            say_and_wait(lena, 4);
            game.bag[mon_data::IT_DRAWING_PAGE] = 1;
            const char* got = "Fletcher got a DRAWING PAGE!";
            say_and_wait(&got, 1);
            const char* think[2] = { "That's Dad's CRITTER CALL... And that looks like...", "...no. Lots of kids draw." };
            say_and_wait(think, 2);
        }

        if(bn::string_view(t.id) == "remy" && ! game.bag[mon_data::IT_HEADLAMP])
        {
            // remyHeadlamp
            game.bag[mon_data::IT_HEADLAMP] = 1;
            const char* lamp[2] = { "Fletcher got Remy's HEADLAMP!", "It turns on by itself when it gets dark. It lights up the Dark Forest, too." };
            say_and_wait(lamp, 2);
        }

        if(bn::string_view(t.id) == "thornton")
        {
            // thorntonNet: a whistle before the zaps, and the GOLDEN NET
            const char* zap[2] = { "Oh, and about my car. The critters only zap it at night.", "Right after I hear a little whistle. Fweee! Then ZAP!" };
            say_and_wait(zap, 2);
            const char* think = "A whistle again...";
            say_and_wait(&think, 1);
            const char* here = "Here. I bought this and never used it. You should have it.";
            say_and_wait(&here, 1);
            game.bag[mon_data::IT_GOLDEN_NET] += 1;
            game.golden_net = true;
            sound::play(sound::fx::SFX_ITEM);
            const char* got[2] = { "Fletcher got the GOLDEN NET!", "It ALWAYS catches a wild critter. Always! Save it for a really special one." };
            say_and_wait(got, 2);
            const char* bye = "Come by and see the car anytime. I mean it.";
            say_and_wait(&bye, 1);
        }

        if(bn::string_view(t.id) == "conrad")
        {
            // conradClue: what he saw (the Zone 7 clue), Fletcher's doubts, and the MOON CHARM
            const char* saw[6] = { "Three nights ago I heard a whistle out here. Fweee!", "Every critter in the woods woke up at once. What a racket!",
                                   "I grabbed my lantern and looked out the window.", "There was a little girl. Small. With a big bow in her hair.",
                                   "She had a shiny whistle on a long cord. She blew it, and the critters went wild.", "Then she ran off toward the houses. Fast!" };
            say_and_wait(saw, 6);
            const char* drop = "She dropped this by my woodpile. Here.";
            say_and_wait(&drop, 1);
            game.bag[mon_data::IT_STAR_WRAPPER] = 1;
            const char* got[2] = { "Fletcher got a TREAT WRAPPER!", "It's a Critter Treats wrapper. There's a purple star sticker on it." };
            say_and_wait(got, 2);
            const char* think[3] = { "A purple star sticker...", "Delaney has stickers like this ALL over her lunchbox.",
                                     "A bow. A whistle. Popsicles. Little sandals. Drawings. And now purple stars..." };
            say_and_wait(think, 3);
            const char* shock[2] = { "It's... it has to be Delaney.", "No. She would never... Would she?" };
            say_and_wait(shock, 2);
            conrad_charm();
            const char* bye = "Come visit anytime. Just... knock first.";
            say_and_wait(&bye, 1);
        }

        if(t.heal_count)
        {
            // a rival battle comes right after (Miss Greta): she patches up your team
            for(critter& m : game.party)
            {
                heal_critter(m);
            }

            say_and_wait(t.heal, t.heal_count);
        }

        line = "Time to go home and tell Dad!";
        say_and_wait(&line, 1);

        if(bn::string_view(t.id) == "greta" && ! game.del3 && game.rival >= 0)
        {
            // delaneyAtExit: on the way out of the park, Delaney is waiting (rival battle 3)
            game.del3 = 1;
            game.biking = false;
            del_exit = true;
            del_x = 222;
            del_y = 108;
            del_facing = DOWN;
            del_exit_due = true;
            go_room = -2;
            go_x = 222;
            go_y = 111;
            go_facing = UP;
            fade_step = 1;
            return;
        }

        if(bn::string_view(t.id) == "conrad" && ! game.del5 && game.rival >= 0)
        {
            // delaneyInWoods: she's waiting at the edge of the Dark Forest (rival battle 5, if he wants)
            game.del5 = 1;
            game.biking = false;
            del_exit = true;
            del_x = 79;
            del_y = 332;
            del_facing = LEFT;
            del_exit_due = true;
            go_room = -2;
            go_x = 77;
            go_y = 332;
            go_facing = RIGHT;
            fade_step = 1;
            return;
        }

        if(bn::string_view(t.id) == "remy" && ! game.del4 && game.rival >= 0)
        {
            // delaneyAtField: her partner just grew into an ADULT, and she's waiting at the soccer field gate
            game.del4 = 1;
            bool already = game.del_grown >= 2;
            game.rival_level = bn::max(game.rival_level, 24);
            game.del_grown = bn::max(game.del_grown, phase_for(game.rival, game.rival_level));   // no second "I grew!" call
            sound::play(sound::fx::SFX_RING);
            const char* ring = "Delaney is calling!";
            say_and_wait(&ring, 1);
            bn::string<96> news("Fletcher! ");

            if(already)
            {
                news.append(species_name(game.rival));
                news.append(" is an ADULT now, remember? We've been training SO hard.");
            }
            else
            {
                news.append("GUESS WHAT! ");
                news.append(species_name(game.rival));
                news.append(" just grew into an ADULT!");
            }

            const char* call[2] = { news.c_str(), "Isn't that SO cool? I'm at the soccer field gate. Come battle me!" };
            say_and_wait(call, 2);
            game.biking = false;
            del_exit = true;
            del_x = 200;
            del_y = 24;
            del_facing = RIGHT;
            del_exit_due = true;
            go_room = -2;
            go_x = 203;
            go_y = 24;
            go_facing = LEFT;
            fade_step = 1;
            return;
        }

        go_home_to_report(t.zone);
    };

    // ionaLapCard: her LAP CARD (the Zone 6 clue), and Fletcher's first real doubts about Delaney
    auto iona_lap_card = [&]()
    {
                // ionaLapCard: her LAP CARD (the Zone 6 clue), and Fletcher's first real doubts about Delaney
                const char* a[2] = { "You're fast, Fletcher! Nobody keeps up with me.", "Hey, want to see something weird? I write down everything I see on my laps." };
                say_and_wait(a, 2);
                const char* b[4] = { "Look. Lap three, this morning.", "A little girl with a polka-dot bow walked past the field.",
                                     "And all the wild critters calmed right down. Like magic!", "You keep my lap card. It looks like a clue!" };
                say_and_wait(b, 4);
                game.bag[mon_data::IT_LAP_CARD] = 1;
                save_due = true;
                const char* got = "Fletcher got Iona's LAP CARD!";
                say_and_wait(&got, 1);
                const char* c[3] = { "A girl with a polka-dot bow...", "A popsicle stick. A bow ribbon. Little sandals. A drawing of Dad's whistle...",
                                     "Delaney has a bow like that. And she LOVES popsicles..." };
                say_and_wait(c, 3);
                const char* d[2] = { "...Delaney?", "No way. She's annoying, but she would never do THAT." };
                say_and_wait(d, 2);
                const char* e[2] = { "Remy is practicing at the south goal. He wants to battle you!", "Go get him! I'm going to run ten more laps." };
                say_and_wait(e, 2);
            };

    // The end (finaleEnd, openEnding): the credits on a black screen, THE END, then the next morning in his room
    auto play_ending = [&]()
    {
        for(int f = 1; f <= FADE_FRAMES; ++f)
        {
            set_fade(f);
            still_frame();
        }

        grass.reset();
        glints.reset();
        lights.reset();
        del_out.reset();
        del_exit = false;
        ray_sprite.reset();
        gate_sprites.clear();
        eagle_sprite.reset();
        zap_sprite.reset();
        family_car.reset();
        visitors.clear();
        banner.hide();
        world.reset();
        room.reset();
        home.people.clear();
        home.pets.clear();
        partner.reset();
        trainers::hide();
        player.set_visible(false);
        sound::update();
        bn::core::update();
        bn::bg_palettes::set_transparent_color(bn::color(0, 0, 0));
        set_fade(0);

        // openEnding: the trainer card, the credits and THE END (no world under them, so nothing to put away)
        struct ending_host final : menu_host
        {
            void put_away() override {}
            void bring_back() override {}
            void save_now() override {}
            [[nodiscard]] bool indoors() const override { return false; }
            [[nodiscard]] int zone_here() const override { return 0; }
            void where(int& x, int& y, bn::istring& label) const override { x = 0; y = 0; label = ""; }
            void home(int& x, int& y) const override { x = 0; y = 0; }
        };

        {
            ending_host none;
            const char* titles[trainer_data::ROUTE_COUNT];
            const char* names[trainer_data::ROUTE_COUNT];

            for(int i = 0; i < trainer_data::ROUTE_COUNT; ++i)
            {
                titles[i] = trainer_data::TRAINERS[i].title;
                names[i] = trainer_data::TRAINERS[i].name;
            }

            run_ending(talk, none, titles, names, trainer_data::ROUTE_COUNT);
        }

        // closeEnding: the next morning
        set_fade(FADE_FRAMES);
        ++game.day;
        game.clock = 8 * 60;

        for(critter& m : game.party)
        {
            heal_critter(m);
        }

        game.finale = 3;
        game.game_done = true;
        game.del_waiting = false;
        del_x = 157;   // she plays in the front yard from now on
        del_y = 292;
        del_facing = DOWN;
        game.morning_after = true;
        save_due = true;
        world.emplace();   // (gone again in the scene swap, while it's black)
        dress_world(*world);
        grass.emplace();
        glints.emplace();
        lights.emplace();
        player.set_visible(true);
        door_x = home_door_x;
        door_y = home_door_y;
        go_room = room_info::HOME2;
        go_x = 2;
        go_y = 7;
        go_facing = DOWN;
        fade_step = FADE_FRAMES;
    };

    // finaleWon: Delaney confesses, Mom and Dad come out, the family talk, Dad sends the critters home, the end
    auto finale_won = [&]()
    {
        game.finale = 2;
        save_due = true;
        const char* a[2] = { "...You won.", "Okay. I'll tell you everything." };
        say_and_wait(a, 2);
        const char* b[2] = { "It was me. I took Dad's CRITTER CALL from the workshop.",
                             "Every night I snuck out. I blew the whistle and left Critter Treats all over the neighborhood." };
        say_and_wait(b, 2);
        const char* c[7] = { "The popsicle stick by the bunnies? That was mine. I ate the last popsicle.",
                             "The bow on the white fence? It fell out of my hair.", "The whistle at dusk by the woods? Me.",
                             "The little sandal prints at the pond? My sandals.", "The drawing at the playground? I drew the whistle. It's so shiny.",
                             "Iona saw me walk past the soccer field. The critters know me now.",
                             "And the wrapper by Old Conrad's woodpile has my star sticker on it." };
        say_and_wait(c, 7);
        const char* d = "But... WHY, Delaney?";
        say_and_wait(&d, 1);
        const char* e[5] = { "Because Dad is always in his workshop.", "And Mom is always worried about YOU and your big adventures.",
                             "Nobody ever notices me. I felt left out.", "When the critters went wild, everybody talked about it.",
                             "And I called you to brag so you would notice me too." };
        say_and_wait(e, 5);
        const char* f = "I'm sorry, Fletcher. I'm really, really sorry.";
        say_and_wait(&f, 1);
        const char* g = "Delaney gave back the CRITTER CALL.";
        say_and_wait(&g, 1);
        game.bag[mon_data::IT_CRITTER_CALL] = 1;
        sound::play(sound::fx::SFX_ITEM);
        const char* h = "Fletcher got Dad's CRITTER CALL!";
        say_and_wait(&h, 1);
        const char* i[3] = { "I'm not mad.", "...Okay, I'm a LITTLE mad.", "But mostly I'm glad it's you and not a monster." };
        say_and_wait(i, 3);
        const char* j = "...A monster? Ha. ...Thanks.";
        say_and_wait(&j, 1);

        // parentsComeOut: Mom and Dad step out of the back door
        sound::play(sound::fx::SFX_DOOR);
        const char* k = "Creeeak... The back door opened. Mom and Dad came out.";
        say_and_wait(&k, 1);
        visitors.clear();
        visitors.push_back(person(MOM, person_item(MOM), 154, 274, DOWN, false));
        visitors.push_back(person(DAD, person_item(DAD), 156, 274, DOWN, false));
        facing = UP;

        const char* l = "Delaney? Fletcher? We heard everything from the kitchen window.";
        say_and_wait(&l, 1);
        const char* m = "My CRITTER CALL...";
        say_and_wait(&m, 1);
        const char* n = "I'm sorry, Mom. I'm sorry, Dad.";
        say_and_wait(&n, 1);
        const char* o[3] = { "Oh, sweetie. Come here.", "You don't have to cause trouble to get our attention.",
                             "We love you just as much as we love your brother. Always. Every single day." };
        say_and_wait(o, 3);
        const char* p = "...Really?";
        say_and_wait(&p, 1);
        const char* q = "Mom gave Delaney a great big hug.";
        say_and_wait(&q, 1);
        const char* r[3] = { "And I've been in that workshop way too much. I'm sorry, kiddo.", "How would you like to be my research assistant?",
                             "You clearly know how to call critters!" };
        say_and_wait(r, 3);
        const char* s = "REALLY?! Yes, yes, YES!";
        say_and_wait(&s, 1);
        const char* t[2] = { "And this Saturday is a girls' day. Just you and me.", "The craft store, ice cream, and anything you want." };
        say_and_wait(t, 2);
        const char* u = "Can we get popsicles?";
        say_and_wait(&u, 1);
        const char* v = "...Yes. We can get popsicles.";
        say_and_wait(&v, 1);
        const char* w[3] = { "And Fletcher...", "You followed every clue. You battled every boss. And you were kind to your sister.",
                             "I'm so proud of you, buddy." };
        say_and_wait(w, 3);
        const char* x = "You calmed the critters and saved the whole neighborhood. Thank you, sweetie.";
        say_and_wait(&x, 1);
        const char* y = "Thanks, Mom. Thanks, Dad.";
        say_and_wait(&y, 1);
        const char* z = "Now, let's send these critters home. Can I have my CRITTER CALL, buddy?";
        say_and_wait(&z, 1);
        const char* aa = "Fletcher handed Dad the CRITTER CALL.";
        say_and_wait(&aa, 1);
        const char* bb = "Easy now... A soft one. Like a lullaby.";
        say_and_wait(&bb, 1);
        sound::play(sound::fx::SFX_WHISTLE);
        const char* cc = "fweee... fweee...";
        say_and_wait(&cc, 1);
        const char* dd[2] = { "The critters calmed down and went home, one by one.", "The whole neighborhood was quiet and peaceful again." };
        say_and_wait(dd, 2);
        const char* ee[2] = { "Here. You keep it, buddy. You earned it.", "Just blow it softly. And only for fun!" };
        say_and_wait(ee, 2);
        const char* ff = "Fletcher kept Dad's CRITTER CALL.";
        say_and_wait(&ff, 1);
        const char* gg = "Okay, everybody. Bedtime! Inside, inside.";
        say_and_wait(&gg, 1);
        play_ending();
    };

    // the park exit (delaneyAtExit, delaneyExitOver): her lines, the battle, then home to tell Dad
    auto delaney_at_exit = [&]()
    {
        del_exit_due = false;

        if(game.finale == 1)
        {
            // finaleScene: that night, in the back yard
            bool again = game.finale_tries > 0;
            ++game.finale_tries;

            if(again)
            {
                const char* a = "Back in the back yard...";
                say_and_wait(&a, 1);
                const char* b[2] = { "You came back.", "...Okay. One more time. If I win, you stop looking for clues. Deal?" };
                say_and_wait(b, 2);
            }
            else
            {
                const char* a[2] = { "That night...", "In the back yard, behind the house..." };
                say_and_wait(a, 2);
                const char* b = "Eyes glow in the dark all around the yard. Critters from every part of the neighborhood!";
                say_and_wait(&b, 1);
                const char* c[2] = { "You came.", "Look. They all came too. They come when I call them." };
                say_and_wait(c, 2);
                sound::play(sound::fx::SFX_WHISTLE);
                const char* d[2] = { "Delaney lifted a shiny silver whistle on a long cord.", "Fweeeeee!" };
                say_and_wait(d, 2);
                const char* e = "The eyes all shuffle a little closer...";
                say_and_wait(&e, 1);
                const char* f[2] = { "That's Dad's CRITTER CALL!", "Delaney... it WAS you." };
                say_and_wait(f, 2);
                const char* g = "Don't say anything yet. Battle me first.";
                say_and_wait(&g, 1);
                const char* h = "If I win, you have to stop looking for clues. Deal?";
                say_and_wait(&h, 1);
                const char* i = "...Deal.";
                say_and_wait(&i, 1);
            }

            bool won = rival_battle(4);
            game.del_gloat = false;
            game.del_after_at = -1;

            if(! won)
            {
                del_exit = false;   // the one rematch in the game: home to Mom, and the back yard is still waiting
                finale_lost = true;
                return;
            }

            finale_won();
            return;
        }

        if(game.del5 == 1)
        {
            // battle 5 at the edge of the Dark Forest (delaneyInWoods, delaneyWoodsSkip, delaneyWoodsOver)
            const char* first = "At the edge of the Dark Forest...";
            say_and_wait(&first, 1);
            const char* a[2] = { "Fletcher! What were you doing in the WOODS?!", "It's dark in there. And spooky. And Old Conrad lives in there!" };
            say_and_wait(a, 2);
            const char* b = "Did he... um... say anything? About anybody?";
            say_and_wait(&b, 1);
            const char* c = "He saw a little girl with a bow. And a whistle.";
            say_and_wait(&c, 1);
            const char* d[2] = { "Wh-what? That's silly. Lots of girls have bows!", "Just... stay out of the woods, okay? Promise?" };
            say_and_wait(d, 2);
            const char* ask = "...Want to battle? I've been training. A LOT.";
            talk.say(&ask, 1, true);

            while(talk.open())
            {
                still_frame();
            }

            if(! talk.answer())
            {
                game.del5 = 4;
                const char* pout[2] = { "Fine! Be that way.", "...Just stay out of the woods, okay?" };
                say_and_wait(pout, 2);
                del_runs_off(RIGHT);   // (east, toward home)
                go_home_to_report(7);
                return;
            }

            bool won = rival_battle(3);
            game.del5 = won ? 2 : 3;

            if(won)
            {
                const char* pout = "Hmph. You got lucky.";
                say_and_wait(&pout, 1);
                const char* bat = "Delaney has a Flitterbat... Those only live in the Dark Forest.";
                say_and_wait(&bat, 1);
                const char* bye = "I... found it! In our yard! Bye!";
                say_and_wait(&bye, 1);
                del_runs_off(RIGHT);   // (east, toward home)
                go_home_to_report(7);
            }
            else
            {
                del_exit = false;
                game.report = 7;
            }

            return;
        }

        if(game.del4 == 1)
        {
            // battle 4 at the soccer field gate (delaneyAtField, delaneyFieldOver)
            const char* first = "At the soccer field gate...";
            say_and_wait(&first, 1);
            bn::string<80> look("Look at ");
            look.append(species_name(game.rival));
            look.append("! All grown up. An ADULT!");
            const char* lines[3] = { "There you are, slow-mo!", look.c_str(), "I scored a goal on Goalie Kip, too. Well, almost. Now battle me!" };
            say_and_wait(lines, 3);
            bool won = rival_battle(2);
            game.del4 = won ? 2 : 3;

            if(won)
            {
                const char* pout[2] = { "Hmph. My partner is STILL all grown up. So there.", "I'm going home! ...Stop following me!" };
                say_and_wait(pout, 2);
                del_runs_off(DOWN);   // (south, toward home)
                go_home_to_report(6);
            }
            else
            {
                del_exit = false;
                game.report = 6;
            }

            return;
        }

        const char* first = "On the way out of the park...";
        say_and_wait(&first, 1);
        bn::string<80> team(species_name(game.rival));
        team.append(" and I have been training at the pond. Battle me!");
        const char* lines[3] = { "Took you long enough, slow-mo!", "I beat Miss Greta's quiz first! I knew ALL the fish.", team.c_str() };
        say_and_wait(lines, 3);
        bool won = rival_battle(1);
        game.del3 = won ? 2 : 3;

        if(won)
        {
            const char* pout[2] = { "Hmph. I still got the quiz right first.", "I'm going home! ...Don't follow me!" };
            say_and_wait(pout, 2);
            del_runs_off(UP);   // (north, out the park's only exit)
            go_home_to_report(4);
        }
        else
        {
            del_exit = false;
            game.report = 4;   // a loss whites out home: Mom first, then Dad hears the report
        }
    };

    // clarkDropOff: the first time Fletcher comes near the playground (Zone 5), Clark drops Elodie and Lena off.
    // Elodie runs off to hide while he counts to ten, and Lena sits down to draw at the picnic table.
    auto clark_drop_off = [&]()
    {
        if(game.clark_drop || game.zone < 5 || trainers::boss_beaten("elodie"))
        {
            return false;
        }

        // playDist: within 12 tiles of the playground's fence
        int ox = bn::max(bn::max(47 - tx, 0), tx - 91), oy = bn::max(bn::max(11 - ty, 0), ty - 50);

        if(ox * ox + oy * oy > 12 * 12 || (backdrop_at(tx, ty) == 3 && street_at(tx, ty) == 10))
        {
            return false;   // (not while he's on the lane, where the car drives)
        }


        if(game.elodie_spot < 0)
        {
            game.elodie_spot = roll(3);   // picked once per save
        }

        // the camera pans over to the pad by the swings (cam.pan, 1 s), and Clark's blue SUV drives in down the
        // lane, eases to a stop on the pad (the first spot that fits and isn't where he stands) and honks
        constexpr int8_t STOPS[5][2] = { { 88, 17 }, { 86, 17 }, { 88, 15 }, { 86, 19 }, { 90, 17 } };
        int stop_x = -1, stop_y = -1;

        for(const auto& c : STOPS)
        {
            if(stop_x < 0 && car_fits(c[0], c[1]) && ! (tx >= c[0] && tx <= c[0] + 1 && ty >= c[1] && ty <= c[1] + 1))
            {
                stop_x = c[0];
                stop_y = c[1];
            }
        }

        anim_step = 0;
        int pan_x = 85 * TILE + TILE / 2 - (px + TILE / 2), pan_y = 20 * TILE + TILE / 2 - (py + TILE / 2);
        auto pan = [&](int from_k, int to_k)
        {
            for(int f = 1; f <= 60; ++f)
            {
                int t = f * 1000 / 60, k = t * t / 1000 * (3000 - 2 * t) / 1000;   // Sine.easeInOut (near enough)
                k = from_k + (to_k - from_k) * k / 1000;
                cam_dx = pan_x * k / 1000;
                cam_dy = pan_y * k / 1000;
                car_frame(false);
            }
        };
        pan(0, 1000);
        car_item = &bn::sprite_items::clark_car;

        if(stop_x >= 0 && road_out(stop_x, stop_y, UP, view_x_of(), view_y_of()))
        {
            reverse_cells();   // (in from off screen)
            car_start();
            car_drive(6, true);
            bn::sprite_text_generator gen(fonts::FONT_SMALL);
            gen.set_center_alignment();
            gen.set_bg_priority(0);
            honk_y = car_y - 8;
            gen.generate(-view_x_of() + car_x + 16 - 120, -view_y_of() + honk_y - 80, "BEEP BEEP!", honk);
            sound::play(sound::fx::SFX_BEEP);

            for(int f = 0; f < 42; ++f)
            {
                honk_y = car_y - 8 - f * 6 / 42;
                car_frame(false);
            }

            honk.clear();
        }

        if(stop_x < 0)
        {
            stop_x = STOPS[0][0];   // (no room on the pad: the girls just walk up)
            stop_y = STOPS[0][1];
        }

        // hopOut: the girls appear beside the car, on the playground side, one after the other
        constexpr int8_t SPOTS[7][2] = { { -2, 1 }, { -3, 1 }, { 0, 3 }, { 1, 3 }, { -2, 0 }, { 3, 1 }, { 3, 0 } };
        int elodie = trainers::boss_index("elodie"), lena = trainers::boss_index("lena");
        visitors.clear();
        sound::play(sound::fx::SFX_DOOR);

        for(const auto& o : SPOTS)
        {
            int x = stop_x + o[0], y = stop_y + o[1];

            if(visitors.size() < 2 && ! world->blocked(x, y) && trainers::at(x, y) < 0 && ! (x == tx && y == ty))
            {
                int who = visitors.empty() ? elodie : lena;
                visitors.push_back(person(who, trainer_data::TRAINERS[who].walk, x, y, RIGHT, false));

                for(int f = 0; f < 12; ++f)
                {
                    car_frame(false);
                }
            }
        }

        for(int f = 0; f < 24; ++f)
        {
            car_frame(false);
        }

        cur_speaker = faces::CLARK;
        const char* clark[2] = { "Hi, Fletcher! Here we are, girls. The new playground!", "I'll pick you up before dinner. Have fun!" };
        say_and_wait(clark, 2);
        cur_speaker = faces::ELODIE;
        const char* hi[2] = { "FLETCHER! Hi hi hi!", "Let's play hide and seek! I'm hiding first. Cover your eyes and count to ten!" };
        say_and_wait(hi, 2);
        cur_speaker = faces::LENA;
        const char* draw = "I'm going to draw at the picnic table. Have fun, you two!";
        say_and_wait(&draw, 1);
        cur_speaker = -1;

        // leave: Clark drives on down the lane, and everything fades while Fletcher counts
        if(car && road_out(stop_x, stop_y, DOWN, view_x_of(), view_y_of()))
        {
            car_drive(6, false);
        }

        for(int f = 0; f < 12; ++f)
        {
            car_frame(false);
        }

        for(int f = 1; f <= FADE_FRAMES; ++f)
        {
            set_fade(f);
            car_frame(false);
        }

        car.reset();
        car_item = &bn::sprite_items::mom_car;

        if(lights)
        {
            lights->set_beams(0);
        }

        cam_dx = 0;
        cam_dy = 0;
        visitors.clear();
        game.clark_drop = true;   // (Lena sits down at the picnic table)
        const char* count[2] = { "Fletcher covered his eyes. 1... 2... 3...", "...8... 9... 10!" };
        talk.say(count, 2);

        while(talk.open())
        {
            still_frame();
        }

        for(int f = FADE_FRAMES; f >= 0; --f)
        {
            set_fade(f);
            still_frame();
        }

        const char* ready = "Ready or not, here I come!";
        cur_speaker = faces::FLETCHER;   // (fletcher:laugh)
        say_and_wait(&ready, 1);
        cur_speaker = -1;
        save_due = true;
        return true;
    };

    // elodiePopsOut: she jumps out beside him (to his side, else behind him), BOO!, then her battle
    auto elodie_pops_out = [&](int spot)
    {
        int index = trainers::boss_index("elodie");
        constexpr int TURN[4][2] = { { LEFT, RIGHT }, { LEFT, RIGHT }, { UP, DOWN }, { UP, DOWN } };
        int dirs[3] = { TURN[facing][0], TURN[facing][1], OPPOSITE[facing] };
        int x = -1, y = -1;
        auto free_at = [&](int nx, int ny)
        {
            return ! world->blocked(nx, ny) && trainers::at(nx, ny) < 0 && ! (partner && partner->tx == nx && partner->ty == ny);
        };

        for(int d : dirs)
        {
            int nx = tx + DIR_DX[d], ny = ty + DIR_DY[d];

            if(free_at(nx, ny))
            {
                x = nx;
                y = ny;
                break;
            }
        }

        // all three taken: any open tile around him (her spot is saved, so never a wall or a door)
        for(int dy = -1; dy <= 1 && x < 0; ++dy)
        {
            for(int dx = -1; dx <= 1 && x < 0; ++dx)
            {
                if((dx || dy) && free_at(tx + dx, ty + dy))
                {
                    x = tx + dx;
                    y = ty + dy;
                }
            }
        }

        if(x < 0)
        {
            x = tx + 1;   // (can't happen on today's map: every search spot has an open side)
            y = ty;
        }

        game.elodie_x = x;
        game.elodie_y = y;
        int face = x < tx ? RIGHT : x > tx ? LEFT : y < ty ? DOWN : UP;
        trainers::place(index, x, y, face);
        facing = OPPOSITE[face];
        anim_step = 0;
        anim_clock = 0;
        save_due = true;
        constexpr const char* WHERE[3] = { "Elodie jumped out from behind the swings!", "Elodie jumped out from under the slide!",
                                           "Elodie jumped out from inside the tube!" };
        const char* lines[1] = { WHERE[spot] };
        say_and_wait(lines, 1);
        const char* boo = "BOO!!";
        say_and_wait(&boo, 1);
        trainer_talk(index);
    };

    // playgroundProp's hiding spots: after Lena, checking the right one finds Elodie
    auto hiding_spot = [&](int prop)
    {
        int spot = prop - world_info::PROP_PG_SWINGS;

        if(! game.clark_drop || trainers::boss_beaten("elodie") || game.elodie_x >= 0)
        {
            return false;
        }

        constexpr const char* PLAIN[3] = { "The swings creak in the breeze. Wheee!", "A tall yellow slide. It looks super fast!",
                                           "A green crawl tube. It echoes when you talk. Hello-o-o!" };

        if(! trainers::boss_beaten("lena"))
        {
            const char* lines[2] = { PLAIN[spot], "You hear a giggle somewhere... Where did Elodie go? Maybe Lena knows." };
            say_and_wait(lines, 2);
            return true;
        }

        if(spot != game.elodie_spot)
        {
            constexpr const char* MISS[3] = { "You check behind the swings. Just a squirrel. It looks surprised too!",
                                              "You peek under the slide. Just wood chips... and somebody's lost sock!",
                                              "You look inside the tube. Empty! Echo... echo..." };
            const char* lines[2] = { MISS[spot], "No Elodie here." };
            say_and_wait(lines, 2);
            return true;
        }

        elodie_pops_out(spot);
        return true;
    };

    using away_fn = decltype(put_away);
    using back_fn = decltype(bring_back);
    using keep_fn = decltype(save_here);

    struct host_impl final : menu_host
    {
        away_fn& away;
        back_fn& back;
        keep_fn& keep;
        bool inside;
        int zone;

        int x = 0, y = 0, hx = 0, hy = 0;
        bn::string<64> label;

        host_impl(away_fn& a, back_fn& b, keep_fn& k, bool in, int z) :
            away(a), back(b), keep(k), inside(in), zone(z)
        {
        }

        void where(int& wx, int& wy, bn::istring& l) const override
        {
            wx = x;
            wy = y;
            l = label;
        }

        void home(int& wx, int& wy) const override
        {
            wx = hx;
            wy = hy;
        }

        [[nodiscard]] int zone_here() const override
        {
            return inside ? 0 : zone;
        }

        void put_away() override
        {
            away();
        }

        void bring_back() override
        {
            back();
        }

        void save_now() override
        {
            keep();
        }

        [[nodiscard]] bool indoors() const override
        {
            return inside;
        }
    };

#ifdef TEST_SAY
    talk.say({ "A shiny white SUV. Better not leave fingerprints on it! This extra sentence checks that long lines wrap onto a second page." });
#endif

#ifdef AUTOTOUR
    int tour_leg_index = 0, tour_left = TOUR[0].tiles, frames = 0;
    bool tour_down_is_up = false;
#endif

    if(world)
    {
        check_street();
    }

#ifdef TEST_TRAINER
    trainer_battle(TEST_TRAINER);   // straight into a trainer battle
#endif

#ifdef TEST_ENDING
    play_ending();   // straight to the trainer card, the credits and THE END
#endif

    while(true)
    {
        input::update();
        ++game.play_frames;
        bool a_pressed = input::a_pressed();

        if(fade_step > 0)
        {
            banner.hide();   // before the scene swap needs its video memory
            set_fade(fade_step);

            if(fade_step == FADE_FRAMES)
            {
                // swap scenes while the screen is black
                trainers::hide();
                grass.reset();
                glints.reset();
                lights.reset();
                del_out.reset();
                ray_sprite.reset();
                gate_sprites.clear();
                eagle_sprite.reset();
                zap_sprite.reset();
                family_car.reset();
                banner.hide();
                world.reset();
                room.reset();
                partner.reset();
                home.clear();

                if(go_room == -2)
                {
                    // from outdoors to outdoors (the park exit): let the old map's video memory go first
                    bn::core::update();
                    world.emplace();
                    dress_world(*world);
                    grass.emplace();
                    glints.emplace();
                    lights.emplace();
                    trainers::reset();   // a new Overworld scene: everyone back at their spot
                    last_street = 0;
                    check_street();
                }
                else
                {
                    game.biking = false;   // the bike stays outside
                    room.emplace(go_room);
                    enter_room(go_room);
                    player.set_visible(true);   // (he was in Mom's car)
                }

                tx = go_x;
                ty = go_y;
                facing = go_facing;
                from_x = px = tx * TILE;
                from_y = py = ty * TILE;
                step_frames = 0;
                anim_step = 0;
                anim_clock = 0;
                fade_step = -FADE_FRAMES;
                save_due = true;

                if(game.partner >= 0)
                {
                    // through a door or up the stairs: out of sight until he takes a step
                    partner.emplace(game.partner, tx, ty, facing, true);
                }

                if(ride_drop)
                {
                    ride_drop = false;
                    player.set_visible(false);   // (in the car)
                    car_out = true;

                    if(! ride_drop_off())
                    {
                        door_x = home_door_x;
                        door_y = home_door_y;
                        go_room = room_info::HOME1;
                        go_x = room_info::ROOMS[room_info::HOME1].mat_x;
                        go_y = room_info::ROOMS[room_info::HOME1].mat_y;
                        go_facing = UP;
                        fade_step = FADE_FRAMES;
                    }
                }
            }
            else
            {
                ++fade_step;
            }
        }
        else if(fade_step < 0)
        {
            ++fade_step;
            set_fade(-fade_step);
        }
        else if(talk.open())
        {
            talk.update();
        }
        else if(story.busy())
        {
            int arg = 0;
            int action = story.run(talk, arg);

            if(action == ACT_SHOP)
            {
                shop_dark();
            }
            else if(action == ACT_SLEEP)
            {
                if(talk.answer())
                {
                    sleep_scene();
                }
            }
            else if(action == ACT_RIDE)
            {
                if(talk.answer())
                {
                    // startRide: $200 for gas (or all he has), and the bike goes in the back of the car
                    int paid = bn::min(200, game.money);
                    game.money -= paid;
                    game.biking = false;
                    game.ride_home = paid;
                    story.speaker(faces::MOM_WORRIED);
                    story.say({ "Stay right where you are. I'm on my way!" });
                    story.act(ACT_RIDE_PICKUP);
                }
                else
                {
                    story.speaker(faces::MOM_STERN);
                    story.say({ "Okay. But come STRAIGHT home, please. I mean it!" });
                }
            }
            else if(action == ACT_FISH)
            {
                if(talk.answer())
                {
                    bool standing = false;

                    for(const critter& m : game.party)
                    {
                        standing |= m.hp > 0;
                    }

                    if(! standing)
                    {
                        story.say({ "Your team is too tired to battle. Better rest up at home first." });
                    }
                    else
                    {
                        story.say({ game.bag[mon_data::IT_GOOD_ROD] ? "You cast the GOOD ROD out over the water..." : "You cast your line out over the water...",
                                    ". . .", ". . . . . ." });

                        if(fish_bite())
                        {
                            story.say({ game.bag[mon_data::IT_GOOD_ROD] ? "Whoa! A big bite!" : "Oh! A bite!" });
                            story.act(ACT_FISH_BITE);
                        }
                        else
                        {
                            constexpr const char* NOTHING[3] = { "Not even a nibble...", "Just some pond weed. Maybe try again?",
                                                                 "Something stole the bait! Sneaky." };
                            story.say({ NOTHING[roll(3)] });
                        }
                    }
                }
            }
            else if(action == ACT_RAY_SONG)
            {
                if(talk.answer())
                {
                    // rayListen: stay and listen (B walks away early)
                    ray_listen = true;
                    banner.show("Ray is playing a song... (B: walk away)");
                    sound::tune(sound::fx::SFX_RAY);
                }
                else
                {
                    story.say({ "No problem! I'll be right here, playing for the critters." });
                }
            }
            else if(action == ACT_FISH_BITE)
            {
                battle_setup setup;
                setup.backdrop = backdrop_at(tx, ty);
                setup.foe = roll_fish(tx, ty);
                encounter(setup);
            }
            else if(action == ACT_RIDE_PICKUP)
            {
                if(ride_pickup())
                {
                    story.act(ACT_RIDE_HOME);
                }
                else
                {
                    story.say({ "BEEP BEEP!", "Mom's car pulled up out front. Fletcher hopped in." });
                    story.act(ACT_RIDE_HOME);
                }
            }
            else if(action == ACT_RIDE_HOME)
            {
                // rideHome: the home street, where Mom's car pulls in
                ride_drop = true;
                go_room = -2;
                go_x = PARK_X + 2;
                go_y = PARK_Y + 1;
                go_facing = UP;
                fade_step = 1;
            }
            else if(action)
            {
                do_action(action, arg);
            }
        }
        else if(ray_listen)
        {
            bool whole = ! sound::tune_playing();

            if(whole || input::b_pressed())
            {
                ray_listen = false;
                sound::stop_tune();

                if(! whole)
                {
                    story.say({ "Aw, you're leaving? You'll miss the best part!" });
                }
                else if(! ray_gift)
                {
                    story.say({ "Thanks for listening! The critters love it too." });
                }
                else
                {
                    game.bag[mon_data::IT_ENCORE_CHARM] = 1;
                    save_due = true;
                    story.say({ "Wow. You listened to the whole song! Almost nobody does that.",
                                "I want you to have this. It's my ENCORE CHARM.",
                                "Strum it, and your critters feel great again. Like an encore!" });
                    story.say({ "Fletcher got the ENCORE CHARM!",
                                "Use it from the bag to heal your whole team. It works once in each part of the neighborhood every day." });
                    story.say({ "Good luck out there. Rock on!" });
                }
            }
        }
        else if(int lapped = world && ! step_frames ? trainers::lap_stopped() : -1; lapped >= 0)
        {
            // ionaStops: a "!", she turns to him, then her lines (or the battle)
            int ex, ey, ef;
            trainers::where(lapped, ex, ey, ef);
            facing = OPPOSITE[ef];
            anim_step = 0;
            anim_clock = 0;
            bn::optional<bn::sprite_ptr> bang = bn::sprite_items::exclaim.create_sprite_optional(0, 0);   // an extra: skipped if no room
            if(bang)
            {
                bang->set_z_order(-10);
            }

            for(int f = 0; f < 27; ++f)
            {
                int lift = f < 7 ? f * 3 / 7 : f < 14 ? (14 - f) * 3 / 7 : 0;
                if(bang)
                {
                    bang->set_position(-view_x_of() + ex * TILE + TILE / 2 - 120, -view_y_of() + ey * TILE + TILE / 2 - 30 - lift - 80);
                }
                still_frame();
            }

            if(bang)
            {
                bang->set_visible(false);
            }
            trainer_talk(lapped);
        }
        else if(ike_digit_due && world)
        {
            // ikeDigit: a deal's a deal
            ike_digit_due = false;
            const char* deal[2] = { "Okay, okay. A deal's a deal.", "The LAST number of the code is 3. Shh! Don't tell anybody." };
            say_and_wait(deal, 2);
            bn::string<64> learned[2];
            int n = learn_digit(3, learned);
            bn::string_view lines[2] = { learned[0], learned[1] };
            talk.say_views(lines, n);

            while(talk.open())
            {
                still_frame();
            }

            if(! code_done())
            {
                const char* luck = "You still need the other numbers, though. Good luck!";
                say_and_wait(&luck, 1);
            }

            save_due = true;
        }
        else if(lap_card_due && world)
        {
            lap_card_due = false;
            iona_lap_card();
        }
        else if(del_exit_due && world)
        {
            delaney_at_exit();
        }
        else if(boss_won >= 0 && world)
        {
            int index = boss_won;
            boss_won = -1;
            boss_won_scene(index);
        }
        else if(! step_frames && incoming_call())
        {
            anim_step = 0;
            anim_clock = 0;
        }
        else if(! step_frames && input::select_pressed())
        {
            // toggleBike
            if(! game.bag[mon_data::IT_BIKE])
            {
                talk.say({ "Nothing is set to SELECT yet." });
            }
            else if(room)
            {
                talk.say({ "Mom's number one rule: no riding bikes in the house!" });
            }
            else
            {
                game.biking = ! game.biking;

                if(game.biking)
                {
                    sound::play(sound::fx::SFX_BELL);
                }

                save_due = true;
            }

            anim_step = 0;
            anim_clock = 0;
        }
        else if(! step_frames && input::start_pressed())
        {
            banner.hide();
            host_impl host(put_away, bring_back, save_here, room.has_value(), zone_at(tx, ty));
            host.hx = home_door_x;
            host.hy = home_door_y;

            // whereAmI: in a room, its door outside; else his street, or the nearest one
            if(room)
            {
                bool at_home = room->index() == room_info::HOME1 || room->index() == room_info::HOME2;
                host.x = door_x;
                host.y = door_y;
                host.label = at_home ? "Home" : "A neighbor's house";
            }
            else
            {
                host.x = tx;
                host.y = ty;
                int id = street_at(tx, ty), best = 0, bd = 1 << 30;

                for(int dy = -30; dy <= 30 && ! id; ++dy)
                {
                    for(int dx = -30; dx <= 30; ++dx)
                    {
                        int s = street_at(tx + dx, ty + dy);

                        if(s && dx * dx + dy * dy < bd)
                        {
                            bd = dx * dx + dy * dy;
                            best = s;
                        }
                    }
                }

                if(id)
                {
                    host.label = street_data::NAMES[id - 1];
                }
                else if(best)
                {
                    host.label = "Near ";
                    host.label.append(street_data::NAMES[best - 1]);
                }
                else
                {
                    host.label = "The neighborhood";
                }
            }

            int called = run_menu(talk, host);
            anim_step = 0;
            anim_clock = 0;

            if(called == MENU_BIKE)
            {
                game.biking = ! game.biking;   // the BIKE's USE (toggleBike)

                if(game.biking)
                {
                    sound::play(sound::fx::SFX_BELL);
                }

                save_due = true;
            }
            else if(called == MENU_WALKIE)
            {
                int now = game.day * 1440 + game.clock;
                game.cam_next = now + 180;   // the WALKIE-TALKIE's USE: Desmond answers
                desmond_radio(now);
            }
            else if(called >= 0)
            {
                place_call(called);
            }
        }
        else if(! step_frames && a_pressed)
        {
            int fx = tx + DIR_DX[facing], fy = ty + DIR_DY[facing];

            if(partner && ! partner->hidden && partner->tx == fx && partner->ty == fy)
            {
                // followerTalk: it turns to you
                partner->turn(OPPOSITE[facing]);
                partner_talk(story);
            }
            else if(room)
            {
                if(person* n = home.person_at(fx, fy); n && n->id >= RES_BASE)
                {
                    n->face(OPPOSITE[facing]);
                    resident_talk(n->id - RES_BASE);
                }
                else if(person* np = home.person_at(fx, fy))
                {
                    if(np->id == MOM)
                    {
                        mom_talk(story);
                    }
                    else if(np->id == DAD)
                    {
                        dad_talk(story);
                    }
                    else
                    {
                        delaney_talk(story);
                    }
                }
                else if(house_pet* pet = home.pet_at(fx, fy))
                {
                    pet_talk(story, pet->species);
                }
                else if(room->index() == room_info::HOME2 && room->kind_at(fx, fy) > 0 &&
                        bn::string_view(room_info::KINDS[room->kind_at(fx, fy)]) == "bed_blue" && is_evening())
                {
                    story.say({ "It's getting late. Go to sleep until morning?" }, true);
                    story.act(ACT_SLEEP);
                }
                else if(room->index() == room_info::HOME2 && room->kind_at(fx, fy) > 0 &&
                        bn::string_view(room_info::KINDS[room->kind_at(fx, fy)]) == "pc_desk")
                {
                    // openPC
                    const char* on[2] = { "Fletcher turned on the computer.", "Dad set up a CRITTER BOX on it. Extra critters can rest in here!" };
                    say_and_wait(on, 2);
                    banner.hide();
                    host_impl host(put_away, bring_back, save_here, true, 0);
                    run_pc(talk, host);
                    anim_step = 0;
                    anim_clock = 0;
                }
                else
                {
                    examine_room(talk, *room, fx, fy);
                }
            }
            else if(del_out && ! del_exit && del_out->tx == fx && del_out->ty == fy)
            {
                delaney_out_talk();
            }
            else if(parked_at(fx, fy))
            {
                constexpr const char* CAR[3] = { "Mom's white SUV, parked in front of the garage.",
                                                 "The family car. There's a juice box rolling around in the back seat.",
                                                 "Mom's SUV. Somebody drew a smiley face in the dust on the back window." };
                talk.say(&CAR[roll(3)], 1);
            }
            else if(world && fx == EAGLE_X && fy == EAGLE_Y && eagle_here())
            {
                eagle_talk();
            }
            else if(ray_here(fx, fy))
            {
                // rayTalk
                ray_gift = ! game.bag[mon_data::IT_ENCORE_CHARM];

                if(ray_gift)
                {
                    story.say({ "Hey there! I'm Ray. I play songs for the critters in the park.",
                                "They calm right down when I play. Want to hear my new song?" }, true);
                }
                else
                {
                    story.say({ "Hey, it's my number one fan!", "Want to hear my song again?" }, true);
                }

                story.act(ACT_RAY_SONG);
            }
            else if(int who = trainers::at(fx, fy); who >= 0)
            {
                trainer_talk(who);
            }
            else if(int c = clue_at(fx, fy); c >= 0)
            {
                // takeClue: it goes in the bag
                const trainer_data::clue& clue = trainer_data::CLUES[c];
                game.clues |= 1u << c;
                game.bag[clue.item] = 1;

                if(clue.think_count)
                {
                    say_and_wait(clue.lines, clue.line_count);
                    say_and_wait(clue.think, clue.think_count);
                    talk.say(&clue.got, 1);
                }
                else
                {
                    talk.say(clue.lines, clue.line_count);
                }
            }
            else if(int it = world ? item_at(fx, fy, false) : -1; it >= 0 || (world && (it = item_at(fx, fy, true)) >= 0))
            {
                // takeItem: into the bag, saved, and what he found (tucked-away ones say where first)
                const item_points::point& p = item_points::POINTS[it];
                game.found |= uint64_t(1) << it;
                ++game.bag[p.item];
                save_due = true;
                constexpr const char* WHERE[5] = { "", "Something's tucked inside the mailbox...", "Something's under the car...",
                                                   "Something's rustling in the bush... oh, it's just stuck in the branches!",
                                                   "Something's under the bench..." };
                bn::string<64> got;

                if(p.item == mon_data::IT_GUITAR_PICK)
                {
                    got = "Fletcher found Dad's LUCKY PICK! Better bring it home to Dad.";
                }
                else
                {
                    bn::string<32> name;

                    for(const char* ch = mon_data::ITEM_LIST[p.item].name; *ch; ++ch)
                    {
                        name.push_back(*ch >= 'a' && *ch <= 'z' ? char(*ch - 32) : *ch);
                    }

                    got = "Fletcher found ";
                    got += name[0] == 'A' || name[0] == 'E' || name[0] == 'I' || name[0] == 'O' || name[0] == 'U' ? "an " : "a ";
                    got += name;
                    got += '!';
                }

                if(p.where != item_points::OPEN)
                {
                    talk.say({ WHERE[p.where], got });
                }
                else
                {
                    talk.say({ got });
                }
            }
            else if(int lamp = world ? lantern_at(fx, fy) : -1; lamp >= 0 && ! (game.lanterns & (1 << lamp)))
            {
                // lightLantern: the HEADLAMP shows the little switch, click, it glows, and Conrad's note
                game.lanterns |= 1 << lamp;
                const world_info::lantern_spot& l = world_info::LANTERNS[lamp];
                world->set_override(l.x, l.y - 1, l.lit_stack, false, 1);
                sound::play(sound::fx::SFX_ITEM);
                save_due = true;
                int k = __builtin_popcount(game.lanterns);   // the notes come in order, whichever lantern he finds first
                constexpr const char* NOTES[3][2] = {
                    { "A note is tied to the hook. It says:", "\"KEEP OUT! That means YOU. -H\"" },
                    { "Another note on the hook:", "\"I SAID keep out. ...Still coming? Fine. Watch your step. Roots. -H\"" },
                    { "One more note:", "\"Okay, okay. My cabin is at the end of the trail. Wipe your feet. -H\"" } };
                const char* a[3] = { "An old lantern hangs on an iron hook. It's dark.", "Fletcher shined his HEADLAMP on it. There's a little switch...",
                                     "Click! The lantern glows!" };
                say_and_wait(a, 3);
                say_and_wait(NOTES[k - 1], 2);

                if(k == 1)
                {
                    const char* h = "\"H\"... Old Conrad! These must be his lanterns. They light up his trail.";
                    say_and_wait(&h, 1);
                }

                bn::string<64> count("Lanterns lit: ");
                count.append(bn::to_string<4>(k));
                count.append(" of 3.");
                talk.say({ k >= 3 ? bn::string_view("All three of Conrad's lanterns are glowing. Now follow the trail to his cabin!") : bn::string_view(count) });
            }
            else if(int gear = world ? gear_open(fx, fy) : -1; gear >= 0)
            {
                // pickUpGear: the tile goes away (and stays gone)
                const world_info::gear_spot& g = world_info::GEAR[gear];
                game.cleanup |= 1 << gear;

                if(g.stray)
                {
                    world->clear_override(g.x, g.y);
                }
                else
                {
                    world->set_override(g.x, g.y, g.stack, false);
                }

                sound::play(sound::fx::SFX_ITEM);
                save_due = true;
                int got = __builtin_popcount(game.cleanup);
                bn::string<64> line("Fletcher picked up the ");
                line.append(g.ball ? "soccer ball! (" : "cone! (");
                line.append(bn::to_string<4>(got));
                line.append(" of ");
                line.append(bn::to_string<4>(world_info::GEAR_COUNT));
                line.push_back(')');

                if(got >= world_info::GEAR_COUNT)
                {
                    talk.say({ line, "That's everything! The field is all clean. Go tell Remy!" });
                }
                else
                {
                    talk.say({ line });
                }
            }
            else if(world && prop_at(fx, fy) >= world_info::PROP_PG_SWINGS &&
                    prop_at(fx, fy) <= world_info::PROP_PG_TUBE &&
                    hiding_spot(prop_at(fx, fy)))
            {
            }
            else if(world && prop_at(fx, fy) == world_info::PROP_BIRDHOUSE)
            {
                birdhouse(fx, fy);
            }
            else if(world && prop_at(fx, fy) == world_info::PROP_POND &&
                    prop_at(tx, ty) == world_info::PROP_PIER)
            {
                story.say({ "The water's calm. Cast a line?" }, true);
                story.act(ACT_FISH);
            }
            else
            {
                examine(talk, fx, fy);
            }

            anim_step = 0;
            anim_clock = 0;
        }
        else if(! step_frames)
        {
            int dx = 0, dy = 0;
            bool bike = world && game.biking;
            bool run = ! bike && (save::opts().run ? ! input::b_held() : input::b_held());   // Running: Hold B or Always Run
#ifdef AUTOTOUR
            if(tour_left == 0)
            {
                tour_leg_index = (tour_leg_index + 1) % 4;
                tour_left = TOUR[tour_leg_index].tiles;
            }
            --tour_left;
            int d = TOUR[tour_leg_index].dir;
            if(d == DOWN && tour_down_is_up)
            {
                d = UP;
            }
            dx = d == RIGHT ? 1 : d == LEFT ? -1 : 0;
            dy = d == DOWN ? 1 : d == UP ? -1 : 0;
            if(ty + dy >= world_info::HEIGHT - 2 || ty + dy <= 1)
            {
                tour_down_is_up = ! tour_down_is_up;   // turn around at the top and bottom edges
                dy = -dy;
                d = d == DOWN ? UP : DOWN;
            }
            facing = d;
            run = true;
#else
            if(turn_back >= 0)
            {
                facing = turn_back;
                dx = DIR_DX[facing];
                dy = DIR_DY[facing];
                run = false;
                turn_back = -1;
            }
            else
            {
                int was_facing = facing;

                if(input::left_held())       { dx = -1; facing = LEFT; }
                else if(input::right_held()) { dx = 1;  facing = RIGHT; }
                else if(input::up_held())    { dy = -1; facing = UP; }
                else if(input::down_held())  { dy = 1;  facing = DOWN; }

                // engine.js: from standing, a tap toward a new way only turns him; he walks once it's held ~70 ms
                bool walking_on = int(game.play_frames) - step_ended_at <= 1;

                if(! (dx || dy))
                {
                    tap_hold = 0;
                }
                else if(tap_hold == 0 && facing != was_facing && ! walking_on)
                {
                    tap_hold = 1;
                    dx = dy = 0;
                }
                else if(tap_hold > 0 && tap_hold < 5)
                {
                    ++tap_hold;
                    dx = dy = 0;
                }
                else
                {
                    tap_hold = 0;
                }
            }
#endif

            bool blocked;
            bool hop = false;
#ifdef AUTOTOUR
            blocked = false;
#else
            auto outdoors_blocked = [&](int x, int y)
            {
                return world->blocked(x, y) || trainers::at(x, y) >= 0 || (del_out && del_out->tx == x && del_out->ty == y) ||
                       ray_here(x, y) || clue_at(x, y) >= 0 || gate_shut(x, y) || item_at(x, y, false) >= 0 ||
                       (x == EAGLE_X && y == EAGLE_Y && eagle_here()) || parked_at(x, y);
            };
            blocked = room ? room->blocked(tx + dx, ty + dy, facing) || home.occupied(tx + dx, ty + dy)
                           : outdoors_blocked(tx + dx, ty + dy);

            // one-way ledges: walking (or riding) down onto one hops him clear over it, if the tile past it is open
            if(world && dx == 0 && dy == 1 && ledges::at(tx, ty + 1) && ! outdoors_blocked(tx, ty + 2))
            {
                hop = true;
                blocked = false;
            }
#endif

            if(room && dy == 1 && room->on_mat(tx, ty))
            {
                // pressing down on the mat walks out the front door (Room.onPush), unless someone stops him
                if(! (room->index() == room_info::HOME1 && home_mat_stop(story)))
                {
                    sound::play(sound::fx::SFX_DOOR);
                    go_room = -2;
                    go_x = door_x;
                    go_y = door_y + 1;
                    go_facing = DOWN;
                    fade_step = 1;
                }
            }
            else if((dx || dy) && ! blocked)
            {
                int frames = bike ? BIKE_FRAMES : run ? RUN_FRAMES : WALK_FRAMES;   // hold B to run, as in the web game

                if(partner)
                {
                    // into the spot he just left (over the ledge after him, if he hopped one last step)
                    partner->follow(tx, ty, hop ? WALK_FRAMES : frames, ! hop && (bike || run), world && ledges::at(tx, ty - 1));
                }

                from_x = tx * TILE;
                from_y = ty * TILE;
                tx += dx;
                ty += dy;
                step_frame = 0;
                step_frames = frames;
                hopping = hop;

                if(hop)
                {
                    ++ty;   // clear over the ledge
                    step_frames = WALK_FRAMES * 22 / 10;
                    sound::play(sound::fx::SFX_LEDGE);
                }
            }
            else if(! (dx || dy))
            {
                anim_step = 0;
                anim_clock = 0;
            }
            else if(int(game.play_frames) - bump_at > 25)
            {
                // walking into something: a bump, at most every 420 ms
                bump_at = int(game.play_frames);
                sound::play(sound::fx::SFX_BUMP);
            }
        }

        bool moving = step_frames != 0;

        if(moving)
        {
            ++step_frame;
            px = from_x + (tx * TILE - from_x) * step_frame / step_frames;
            py = from_y + (ty * TILE - from_y) * step_frame / step_frames;

            // the walk cycle speeds up with the step, like Phaser's anims.timeScale = WALK_MS / ms
            anim_clock += hopping ? 2 : step_frames == BIKE_FRAMES ? 3 : 2 * WALK_FRAMES / step_frames;   // the bike: timeScale 1.5
            hop_lift = hopping ? 48 * step_frame * (step_frames - step_frame) / (step_frames * step_frames) : 0;   // up to 12 px
            if(anim_clock >= ANIM_HALF_FRAMES)
            {
                anim_clock -= ANIM_HALF_FRAMES;
                anim_step = (anim_step + 1) % 4;
            }

            if(step_frame == step_frames)
            {
                step_frames = 0;
                hopping = false;
                hop_lift = 0;
                step_ended_at = int(game.play_frames);
                save_due = true;

                // arrived: doors outdoors (Overworld.onArrive), stairs indoors (Room.onArrive)
                if(world)
                {
#ifndef AUTOTOUR
                    int r = door_room(tx, ty);
                    critter foe;
                    int backdrop = 0;
                    int z = zone_at(tx, ty);
                    int sight = 0;
                    check_street();

                    if(z <= game.zone)
                    {
                        hint_at(z);
                    }

                    if(z > game.zone)
                    {
                        // too far for now: Dad calls, and Fletcher walks back the way he came
                        turn_back_lines(story);
                        turn_back = OPPOSITE[facing];
                    }
                    else if(sound_clue(z))
                    {
                    }
                    else if(z == 5 && clark_drop_off())
                    {
                    }
                    else if(eagle_here() && game.eagle_seen_day != game.day && bn::abs(tx - EAGLE_X) + bn::abs(ty - EAGLE_Y) <= 8)
                    {
                        game.eagle_seen_day = game.day;
                        sound::play(sound::fx::SFX_ENCOUNTER);
                        bool seen = game.seen & (uint64_t(1) << mon_data::SP_LIBERTALON);
                        story.say({ "SCREEEE!", "A giant eagle with a white head is standing by the pier!",
                                    seen ? "It's LIBERTALON!" : "It's the mystery critter!" });
                    }
                    else if(game.finale == 1 && game.rival >= 0 && tx >= 146 && tx <= 161 && ty >= 270 && ty <= 282 &&
                            party_standing())
                    {
                        // finaleCheck: "That night...", Fletcher and Delaney face to face in the back yard
                        if(! is_night())
                        {
                            game.clock = 20 * 60 + 30;
                        }

                        game.biking = false;
                        del_exit = true;
                        del_x = 155;
                        del_y = 274;
                        del_facing = DOWN;
                        del_exit_due = true;
                        go_room = -2;
                        go_x = 155;
                        go_y = 278;
                        go_facing = UP;
                        fade_step = 1;
                    }
                    else if(int seen_by = trainers::sees(ground, tx, ty, sight); seen_by >= 0)
                    {
                        trainer_spots(seen_by, sight);
                    }
                    else if(wild_encounter(tx, ty, grass_at(tx, ty) != 0, foe, backdrop))
                    {
                        if(partner)
                        {
                            partner->update(false);
                        }

                        battle_setup setup;
                        setup.backdrop = backdrop;
                        setup.foe = foe;
                        encounter(setup);
                    }
                    else if(r >= 0)
                    {
                        sound::play(sound::fx::SFX_DOOR);
                        door_x = tx;
                        door_y = ty;
                        go_room = r;
                        go_x = room_info::ROOMS[r].mat_x;
                        go_y = room_info::ROOMS[r].mat_y;
                        go_facing = UP;
                        fade_step = 1;
                    }
#endif
                }
                else if(const room_info::warp* w = room->warp_at(tx, ty))
                {
                    sound::play(sound::fx::SFX_STAIRS);   // the only warps are the stairs (rooms.js climb)
                    go_room = w->to;
                    go_x = w->to_x;
                    go_y = w->to_y;
                    go_facing = w->facing;
                    fade_step = 1;
                }
            }
        }

        if(room && fade_step == 0)
        {
            tick_people();
        }

        if(partner)
        {
            partner->update(moving);
        }

        if(world)
        {
            // they pace around while nothing else is going on; one that turned or stepped may now see him (npcSettled)
            bool paused = fade_step != 0 || talk.open() || story.busy();
            tick_trainers(paused);
            int turned = trainers::settled();
            int sight = 0;
            int seen_by;

            if(turned >= 0 && ! paused && ! step_frames && (seen_by = trainers::sees(ground, tx, ty, sight)) >= 0)
            {
                trainer_spots(seen_by, sight);
            }
        }

        banner.update();
        draw_scene(moving);

#ifdef AUTOTOUR
        // the check itself is slow, so run it every 16th frame and don't count the frame after it
        ++frames;
        if(frames > 30 && frames % 16 != 1)
        {
            BN_ASSERT(bn::core::last_missed_frames() == 0, "missed frame at ", px, ", ", py);
        }
        if(frames % 16 == 0)
        {
            world->check();
        }
#endif

        // (a story moment waiting for its first frame counts too: a save before it could lose it to a power cut)
        bool busy = fade_step != 0 || talk.open() || story.busy() || delaney_leaving || boss_won >= 0 ||
                    (world && (del_exit_due || ike_digit_due || lap_card_due));

        if(! busy)
        {
            tick_clock();

            if(world)
            {
                birdhouse_chirps();
            }
        }

        if(busy)
        {
            save_due = true;   // whatever happened (lines, a pet joining, a battle) is saved once it's over
        }
        else if(save_due && ! step_frames && turn_back < 0)
        {
            save_due = false;
            save::place here;
            here.room = room ? room->index() : -1;
            here.x = tx;
            here.y = ty;
            here.facing = facing;
            here.door_x = door_x;
            here.door_y = door_y;
            save::write(here);
        }

        // musicForPlace(): inside a house, or the zone he stands in
        sound::want(room ? int(audio_info::SONG_HOME) : sound::zone_song(zone_at(tx, ty)));

        input::set_busy(busy);
        sound::update();
        bn::core::update();
#ifdef PROFILE_CPU
        cpu_now = (bn::core::last_cpu_usage() * 1000).right_shift_integer();
        cpu_max = bn::max(int(cpu_max), int(cpu_now));
#endif
    }
}
