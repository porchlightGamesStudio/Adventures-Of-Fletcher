#include "trainers.h"
#include "world_info.h"

#include "bn_common.h"
#include "bn_random.h"
#include "bn_vector.h"
#include "bn_sprites.h"
#include "bn_sprite_tiles.h"
#include "bn_sprite_palettes.h"

#include "encounters.h"
#include "story.h"
#include "trainer_data.h"

namespace trainers
{
    namespace
    {
        using trainer_data::TRAINERS;
        using trainer_data::COUNT;

        constexpr int TILE = 16;
        constexpr int NEAR = 3 * TILE;     // how far past the screen's edges trainers keep their sprites
        constexpr int MAX_NEAR = 6;
        // engine.js WANDER: a decision every 1.8-4.2 s, a step 40% of the time, 320 ms a step
        constexpr int WANDER_MIN = 108, WANDER_MAX = 252, WANDER_STEP_FRAMES = 19, STEP_PERCENT = 40;
        // engine.js ZOOM (Rhett on his scooter): 0.35-1.1 s, a step 80% of the time, 150 ms a step
        constexpr int ZOOM_MIN = 21, ZOOM_MAX = 66, ZOOM_STEP_FRAMES = 9, ZOOM_STEP_PERCENT = 80;
        constexpr int TURNS[4][2] = { { LEFT, RIGHT }, { LEFT, RIGHT }, { UP, DOWN }, { UP, DOWN } };

        struct spot
        {
            int tx, ty, facing, wait;
        };

        struct near_one
        {
            int index;
            person p;
        };

        BN_DATA_EWRAM_BSS spot spots[COUNT];
        BN_DATA_EWRAM_BSS bn::vector<near_one, MAX_NEAR> near;
        bn::random rng;
        int last_settled = -1;

        near_one* find_near(int index)
        {
            for(near_one& n : near)
            {
                if(n.index == index)
                {
                    return &n;
                }
            }

            return nullptr;
        }

        // the near ones' sprites are where they really are
        void sync(near_one& n)
        {
            spot& s = spots[n.index];
            s.tx = n.p.tx;
            s.ty = n.p.ty;
            s.facing = n.p.facing;
        }

        // a boss is out there once their zone is open (spawnBosses)
        [[nodiscard]] bool present(int index)
        {
            const trainer_data::trainer& t = TRAINERS[index];

            if(t.appear == 1 && ! game.clark_drop)
            {
                return false;   // Lena: once Clark drops the girls off at the playground
            }

            if(t.appear == 2 && game.elodie_x < 0)
            {
                return false;   // Elodie: once she jumps out of her hiding spot
            }

            return ! t.boss || t.zone <= game.zone;
        }

        // addBoss: their later look once the story moves on (Jonas's bike gets fixed)
        const bn::sprite_item& look(int index)
        {
            return later(index) ? TRAINERS[index].later_walk : TRAINERS[index].walk;
        }

        [[nodiscard]] bool beaten_today(int index)
        {
            int day = game.trainer_day[index];
            return day >= 0 && day >= game.day;
        }

        // npcCanGo: inside its radius, out of Fletcher's, his partner's and everyone's way
        bool can_go(const ground& g, int index, int x, int y, int ptx, int pty, int to_x, int to_y, int fx, int fy)
        {
            const trainer_data::trainer& t = TRAINERS[index];
            int dx = x - t.x, dy = y - t.y;

            if(dx * dx + dy * dy > t.radius * t.radius)
            {
                return false;
            }

            if((x == ptx && y == pty) || (x == to_x && y == to_y) || (x == fx && y == fy))
            {
                return false;
            }

            if(g.keep_off(x, y))
            {
                return false;
            }

            for(int i = 0; i < COUNT; ++i)
            {
                if(i != index && spots[i].tx == x && spots[i].ty == y && present(i))
                {
                    return false;
                }
            }

            return true;
        }
    }

    // ---------------------------------------------------------------- Iona's laps (zones.js lapLoop, lapTick)

    namespace
    {
        constexpr int LAP_X0 = 206, LAP_Y0 = 9, LAP_X1 = 232, LAP_Y1 = 52;   // SOCCER.lane: the inner lane
        constexpr int LAP_FRAMES = 9;   // LAP_MS: a tile every 150 ms

        struct lapper
        {
            int lane = 0, at = -1, wait = 0;
            bool stopped = false;
        };

        lapper lap;
        int lap_stop = -1;

        int lap_length(int lane)
        {
            return 2 * ((LAP_X1 - LAP_X0 + 2 * lane) + (LAP_Y1 - LAP_Y0 + 2 * lane));
        }

        // counterclockwise: down the west side, east along the south, up the east, west along the north
        void lap_tile(int lane, int k, int& x, int& y)
        {
            int x0 = LAP_X0 - lane, y0 = LAP_Y0 - lane, x1 = LAP_X1 + lane, y1 = LAP_Y1 + lane;
            int w = x1 - x0, h = y1 - y0;
            k %= 2 * (w + h);

            if(k < h)
            {
                x = x0;
                y = y0 + k;
            }
            else if(k < h + w)
            {
                x = x0 + k - h;
                y = y1;
            }
            else if(k < 2 * h + w)
            {
                x = x1;
                y = y1 - (k - h - w);
            }
            else
            {
                x = x1 - (k - 2 * h - w);
                y = y0;
            }
        }

        int lap_index(int lane, int x, int y)
        {
            for(int k = 0; k < lap_length(lane); ++k)
            {
                int lx, ly;
                lap_tile(lane, k, lx, ly);

                if(lx == x && ly == y)
                {
                    return k;
                }
            }

            return -1;
        }

        int dir_to(int fx, int fy, int x, int y)
        {
            return x > fx ? RIGHT : x < fx ? LEFT : y > fy ? DOWN : UP;
        }

        void lap_step(int index, int x, int y, int dir)
        {
            spot& s = spots[index];

            if(near_one* n = find_near(index))
            {
                n->p.step(dir, LAP_FRAMES);
            }

            s.tx = x;
            s.ty = y;
            s.facing = dir;
            lap.wait = LAP_FRAMES;
        }

        // one frame of Iona's running (it only runs while nothing else is going on)
        void lap_tick(const ground& g, int index, int ptx, int pty, int to_x, int to_y, int fx, int fy)
        {
            spot& s = spots[index];

            if(lap.at < 0)
            {
                lap.lane = 0;
                lap.at = bn::max(0, lap_index(0, s.tx, s.ty));
            }

            if(--lap.wait > 0)
            {
                return;
            }

            int nx, ny;
            lap_tile(lap.lane, lap.at + 1, nx, ny);
            int dir = dir_to(s.tx, s.ty, nx, ny);
            bool in_lane = (ptx == nx && pty == ny) || (to_x == nx && to_y == ny);

            if(in_lane)
            {
                // Fletcher stepped into her lane: she stops and talks (once he stands still)
                if(! lap.stopped && ptx == to_x && pty == to_y)
                {
                    lap.stopped = true;
                    s.facing = dir;

                    if(near_one* n = find_near(index))
                    {
                        n->p.face(dir);
                    }

                    lap_stop = index;
                }

                lap.wait = 15;
                return;
            }

            lap.stopped = false;

            auto in_way = [&](int x, int y)
            {
                return g.blocked(x, y) || (x == fx && y == fy) || (x == ptx && y == pty) || (x == to_x && y == to_y);
            };

            if(in_way(nx, ny))
            {
                // someone is in her lane: she hops over to the other lane, if it's clear there
                int other = 1 - lap.lane;

                for(int k = 0; k < lap_length(other); ++k)
                {
                    int ox, oy;
                    lap_tile(other, k, ox, oy);

                    if(bn::abs(ox - s.tx) + bn::abs(oy - s.ty) == 1 && ! in_way(ox, oy))
                    {
                        lap.lane = other;
                        lap.at = k;
                        lap_step(index, ox, oy, dir_to(s.tx, s.ty, ox, oy));
                        return;
                    }
                }

                lap.wait = 12;
                return;
            }

            lap.at = (lap.at + 1) % lap_length(lap.lane);
            lap_step(index, nx, ny, dir);
        }
    }

    int lap_stopped()
    {
        int index = lap_stop;
        lap_stop = -1;
        return index;
    }

    void reset()
    {
        lap_stop = -1;   // (Iona keeps running where she was: a battle or a house doesn't stop her laps)

        near.clear();
        last_settled = -1;

        for(int i = 0; i < COUNT; ++i)
        {
            spots[i] = spot{ TRAINERS[i].x, TRAINERS[i].y, TRAINERS[i].facing, -1 };

            if(TRAINERS[i].appear == 2 && game.elodie_x >= 0)
            {
                spots[i].tx = game.elodie_x;   // Elodie stays where she jumped out (at: flags.elodieAt)
                spots[i].ty = game.elodie_y;
            }

            if(TRAINERS[i].appear == 3 && lap.at >= 0)
            {
                int x, y;
                lap_tile(lap.lane, lap.at, x, y);
                spots[i].tx = x;
                spots[i].ty = y;
            }
        }
    }

    void place(int index, int tx, int ty, int facing)
    {
        for(int i = 0; i < near.size(); ++i)
        {
            if(near[i].index == index)
            {
                near.erase(near.begin() + i);
                break;
            }
        }

        spots[index] = spot{ tx, ty, facing, -1 };
    }

    bool later(int index)
    {
        const trainer_data::trainer& t = TRAINERS[index];

        if(t.later_boss >= 0)
        {
            return game.trainer_day[t.later_boss] >= 0;
        }

        return t.later_zone && game.zone >= t.later_zone;
    }

    void hide()
    {
        for(near_one& n : near)
        {
            sync(n);
        }

        near.clear();
    }

    void update(const ground& g, int view_x, int view_y, bool paused, int ptx, int pty, int to_x, int to_y,
                int fx, int fy)
    {
        // sprites for the ones near the screen
        for(int i = 0; i < near.size();)
        {
            near_one& n = near[i];
            int x = n.p.px(), y = n.p.py();

            if(! n.p.moving() && (x < view_x - NEAR || x > view_x + 240 + NEAR || y < view_y - NEAR || y > view_y + 160 + NEAR))
            {
                sync(n);
                near.erase(near.begin() + i);
            }
            else
            {
                ++i;
            }
        }

        for(int i = 0; i < COUNT && ! near.full(); ++i)
        {
            int x = spots[i].tx * TILE, y = spots[i].ty * TILE;

            if(x >= view_x - NEAR && x <= view_x + 240 + NEAR && y >= view_y - NEAR && y <= view_y + 160 + NEAR &&
               present(i) && ! find_near(i))
            {
                // a walker's sprite can't fail softly: wait a frame if the sprites, tiles or palettes are short
                if(bn::sprites::available_items_count() < 4 || bn::sprite_tiles::available_tiles_count() < 32 ||
                   bn::sprite_palettes::available_colors_count() < 16)
                {
                    break;
                }

                near.push_back(near_one{ i, person(i, look(i), spots[i].tx, spots[i].ty, spots[i].facing, true) });
            }
        }

        for(near_one& n : near)
        {
            bool was_moving = n.p.moving();
            n.p.update();

            if(was_moving && ! n.p.moving())
            {
                sync(n);
                last_settled = n.index;
            }

            if(paused || n.p.moving() || ! n.p.path.empty() || (TRAINERS[n.index].boss && ! TRAINERS[n.index].radius))
            {
                continue;
            }

            spot& s = spots[n.index];

            bool zoom = TRAINERS[n.index].zoom;

            if(s.wait < 0)
            {
                s.wait = zoom ? ZOOM_MIN + rng.get_int(ZOOM_MAX - ZOOM_MIN) : WANDER_MIN + rng.get_int(WANDER_MAX - WANDER_MIN);
            }

            if(--s.wait > 0)
            {
                continue;
            }

            s.wait = -1;
            int dir = n.p.facing;
            int x = n.p.tx + DIR_DX[dir], y = n.p.ty + DIR_DY[dir];

            if(rng.get_int(100) < (zoom ? ZOOM_STEP_PERCENT : STEP_PERCENT) && can_go(g, n.index, x, y, ptx, pty, to_x, to_y, fx, fy))
            {
                n.p.step(dir, zoom ? ZOOM_STEP_FRAMES : WANDER_STEP_FRAMES);
                s.tx = x;   // its tile is claimed as it sets off
                s.ty = y;
            }
            else
            {
                n.p.face(TURNS[dir][rng.get_int(2)]);
                sync(n);
                last_settled = n.index;
            }
        }

        if(! paused)
        {
            for(int i = trainer_data::ROUTE_COUNT; i < COUNT; ++i)
            {
                if(TRAINERS[i].appear == 3 && present(i))
                {
                    lap_tick(g, i, ptx, pty, to_x, to_y, fx, fy);   // Iona runs her laps
                }
            }
        }
    }

    void draw(int left, int top)
    {
        for(near_one& n : near)
        {
            n.p.draw(left, top);
        }
    }

    int at(int tx, int ty)
    {
        for(int i = 0; i < COUNT; ++i)
        {
            if(spots[i].tx == tx && spots[i].ty == ty && present(i))
            {
                return i;
            }
        }

        return -1;
    }

    int sees(const ground& g, int ptx, int pty, int& distance)
    {
        bool standing = false;

        for(const critter& m : game.party)
        {
            standing |= m.hp > 0;
        }

        if(! standing)
        {
            return -1;
        }

        for(const near_one& n : near)
        {
            if(n.p.moving() || TRAINERS[n.index].boss || beaten_today(n.index))   // bosses wait to be talked to
            {
                continue;
            }

            int dx = DIR_DX[n.p.facing], dy = DIR_DY[n.p.facing];
            int ox = ptx - n.p.tx, oy = pty - n.p.ty;
            int d = dx ? ox * dx : oy * dy;

            if((dx ? oy : ox) != 0 || d < 1 || d > trainer_data::SIGHT)
            {
                continue;
            }

            bool clear = true;

            for(int k = 1; k < d && clear; ++k)
            {
                clear = ! g.blocked(n.p.tx + dx * k, n.p.ty + dy * k);
            }

            if(clear)
            {
                distance = d;
                return n.index;
            }
        }

        return -1;
    }

    int settled()
    {
        int i = last_settled;
        last_settled = -1;
        return i;
    }

    person* walker(int index)
    {
        near_one* n = find_near(index);
        return n ? &n->p : nullptr;
    }

    void where(int index, int& tx, int& ty, int& facing)
    {
        if(near_one* n = find_near(index))
        {
            sync(*n);
        }

        tx = spots[index].tx;
        ty = spots[index].ty;
        facing = spots[index].facing;
    }

    void face(int index, int dir)
    {
        if(near_one* n = find_near(index))
        {
            n->p.face(dir);
        }

        spots[index].facing = dir;
        spots[index].wait = -1;
    }

    int boss_index(bn::string_view id)
    {
        for(int i = trainer_data::ROUTE_COUNT; i < COUNT; ++i)
        {
            if(bn::string_view(TRAINERS[i].id) == id)
            {
                return i;
            }
        }

        return -1;
    }

    bool boss_beaten(bn::string_view id)
    {
        int i = boss_index(id);
        return i >= 0 && game.trainer_day[i] >= 0;
    }

    bool boss_ready(int index)
    {
        int needs = TRAINERS[index].needs;

        if(needs == -2)
        {
            return birdhouse_count() >= 5;   // Miss Greta: birdhousesDone
        }

        if(needs == -3)
        {
            // Remy: Iona first, then the field cleaned up (cleanupDone)
            int iona = boss_index("iona");
            return iona >= 0 && game.trainer_day[iona] >= 0 && __builtin_popcount(game.cleanup) >= world_info::GEAR_COUNT;
        }

        if(needs == -5)
        {
            return game.thorn_gate;   // Mr. Thornton: thorntonGateOpen
        }

        if(needs == -4)
        {
            return __builtin_popcount(game.lanterns) >= 3;   // Old Conrad: lanternsDone
        }

        return needs < 0 || game.trainer_day[needs] >= 0;
    }
}
