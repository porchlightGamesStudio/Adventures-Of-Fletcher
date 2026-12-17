#include "night_lights.h"

#include "bn_algorithm.h"

#include "bn_blending.h"
#include "bn_math.h"
#include "bn_window.h"
#include "bn_rect_window.h"
#include "bn_sprite_palette_item.h"
#include "bn_sprites.h"
#include "bn_sprite_palettes.h"

namespace
{
    // The lights are extras: they leave room for what can't do without (dialog text, walkers, the "!" bubble,
    // a critter card), which would stop the game if it couldn't get a sprite or a palette.
    bool sprite_room()
    {
        return bn::sprites::available_items_count() > 48;
    }

    bool palette_room()
    {
        return bn::sprite_palettes::available_colors_count() >= 16 * 5;   // 4 palettes to spare after this one
    }
}
#include "bn_sprite_shape_size.h"

#include "bn_sprite_items_firefly.h"
#include "bn_sprite_items_hole_quad.h"
#include "bn_sprite_items_night_glow.h"
#include "bn_sprite_items_night_light.h"
#include "light_data.h"
#include "people.h"
#include "story.h"

namespace
{
    constexpr int TILE = 16;
    // pool kinds: [radius, strength in hundredths] (setupLights: windows, porch lights, lamps; the moonlight)
    constexpr int KIND_RADIUS[4] = { 16, 20, 44, 26 };
    constexpr int Z_GLOW = 1000, Z_POOL = 2000;   // behind everyone (walker_z is about 90..230)
    // The holes are sprites too (window shapes nobody sees), and every sprite on a scanline shares a fixed time budget.
    // They go last in line, so if a busy row runs out of time it's a bit of a hole that's skipped, never Fletcher.
    constexpr int Z_HOLE = 32000;
    constexpr int WARM[3] = { 31, 28, 22 };       // the light's color as it's added on
    // zones.js CABIN.lights: the two windows, the two lantern posts, the fire pit (in pixels, and the radius)
    constexpr int CABIN_LIGHTS[5][3] = { { 21 * 16 + 22, 324 * 16 + 43, 40 }, { 21 * 16 + 74, 324 * 16 + 43, 40 },
                                         { 22 * 16 + 8, 330 * 16 + 5, 50 }, { 25 * 16 + 8, 330 * 16 + 5, 50 },
                                         { 17 * 16 + 8, 331 * 16 + 7, 48 } };
    // CABIN.lanterns (the hook's tile; lanternLight: the glass hangs on the tile above)
    constexpr int LANTERNS[3][2] = { { 69, 324 }, { 55, 310 }, { 43, 346 } };

    BN_DATA_EWRAM_BSS bn::color pool_colors[4][16];

    int kind_of(int radius)
    {
        for(int k = 0; k < 3; ++k)
        {
            if(KIND_RADIUS[k] == radius)
            {
                return k;
            }
        }

        return 0;
    }
}

void night_lights::update(int view_x, int view_y, int player_x, int player_y, bn::color wash, bn::fixed wash_k,
                          const forest* under_trees)
{
    if(under_trees && under_trees->shade > 0)
    {
        // the shade and the lights at night can't both blend: under the trees the holes are the light
        _shade(view_x, view_y, player_x, player_y, *under_trees);
        _pools.shrink(0);
        _glows.shrink(0);
        return;
    }

    _unshade();
    int k = bn::min(1000, darkness_permille() * 1000 / 550);
    int on = bn::clamp((k - 250) * 1000 / 450, 0, 1000);   // lights flick on as it gets dark
    int glows = 0, pools = 0;

    if(k > 0)
    {
        bn::blending::set_transparency_weights(1, 1);   // pools add their light onto what's under them
    }

    // the warm window, porch and lamp pixels: the wash fades off them as they come on
    if(on > 0)
    {
        // (GLOWS is sorted by y: only the rows on screen, or the loop over the whole map costs a frame)
        const light_data::glow* g_end = light_data::GLOWS + light_data::GLOW_COUNT;
        const light_data::glow* g_it = bn::lower_bound(light_data::GLOWS, g_end, (view_y - TILE) / TILE,
                [](const light_data::glow& a, int row) { return a.y < row; });

        for(; g_it != g_end; ++g_it)
        {
            const light_data::glow& g = *g_it;
            int x = g.x * TILE - view_x, y = g.y * TILE - view_y;

            if(y >= 160)
            {
                break;
            }

            if(x <= -TILE || x >= 240 || y <= -TILE || glows == MAX_GLOWS)
            {
                continue;
            }

            if(glows == _glows.size())
            {
                bn::optional<bn::sprite_ptr> s;

                if(sprite_room() && (! _glows.empty() || palette_room()))
                {
                    s = bn::sprite_items::night_glow.create_sprite_optional(0, 0, g.frame);
                }

                if(! s)
                {
                    break;
                }

                s->set_z_order(Z_GLOW);
                s->set_bg_priority(2);   // over the roofs layer too, like the web's glows (depth 31)
                _glows.push_back(glow_sprite{ bn::move(*s), g.frame });
            }

            glow_sprite& gs = _glows[glows++];

            if(gs.frame != g.frame)
            {
                gs.sprite.set_tiles(bn::sprite_items::night_glow.tiles_item(), g.frame);
                gs.frame = g.frame;
            }

            gs.sprite.set_position(x + 8 - 120, y + 8 - 80);
        }

        if(glows)
        {
            bn::sprite_palette_ptr pal = _glows[0].sprite.palette();
            pal.set_fade(wash, wash_k * (1000 - on) / 1000);
        }
    }

    // the pools: [x, y, kind, strength in hundredths]
    auto pool = [&](int x, int y, int kind, int strength)
    {
        int r = KIND_RADIUS[kind];
        x -= view_x;
        y -= view_y;

        if(x + r <= 0 || x - r >= 240 || y + r <= 0 || y - r >= 160 || pools == MAX_POOLS || strength <= 0)
        {
            return;
        }

        if(! _light_tiles)
        {
            _light_tiles = bn::sprite_items::night_light.tiles_item().create_tiles_optional();

            if(! _light_tiles)
            {
                return;
            }
        }

        // this kind's colors: the brush's 15 levels, times its strength
        // 0..15: the brush's peak. Adding light whitens more than the web's erase (which brings back the day's
        // colors), so it's added at a bit over half strength
        int level = bn::min(15, strength * wash_k.data() * 9 / (100 * 4096));

        if(! _palettes[kind])
        {
            if(! palette_room())
            {
                return;
            }

            for(int i = 0; i < 16; ++i)
            {
                pool_colors[kind][i] = bn::color();
            }

            _palettes[kind] = bn::sprite_palette_ptr::create_new_optional(
                bn::sprite_palette_item(bn::span<const bn::color>(pool_colors[kind], 16), bn::bpp_mode::BPP_4));
            _levels[kind] = -1;

            if(! _palettes[kind])
            {
                return;
            }
        }

        if(_levels[kind] != level)
        {
            _levels[kind] = level;

            for(int i = 1; i < 16; ++i)
            {
                int a = i * level;   // out of 15 * 15
                pool_colors[kind][i] = bn::color(WARM[0] * a / 225, WARM[1] * a / 225, WARM[2] * a / 225);
            }

            _palettes[kind]->set_colors(bn::span<const bn::color>(pool_colors[kind], 16));
        }

        if(! _mats[kind])
        {
            _mats[kind] = bn::sprite_affine_mat_ptr::create_optional();

            if(! _mats[kind])
            {
                return;
            }

            _mats[kind]->set_scale(bn::fixed(r) / 32);
        }

        if(pools == _pools.size())
        {
            if(! sprite_room())
            {
                return;
            }

            bn::optional<bn::sprite_ptr> s = bn::sprite_ptr::create_optional(
                0, 0, bn::sprite_shape_size(bn::sprite_shape::SQUARE, bn::sprite_size::HUGE), *_light_tiles, *_palettes[kind]);

            if(! s)
            {
                return;
            }

            s->set_blending_enabled(true);
            s->set_z_order(Z_POOL);
            _pools.push_back(bn::move(*s));
        }

        bn::sprite_ptr& s = _pools[pools++];
        s.set_palette(*_palettes[kind]);
        s.set_affine_mat(*_mats[kind]);
        s.set_position(x - 120, y - 80);
    };

    if(k > 0)
    {
        // a little moonlight around Fletcher so he never gets lost in the dark
        pool(player_x, player_y, 3, 30 * k / 1000);
    }

    if(on > 0)
    {
        // (POOLS is sorted by y too: the biggest pool reaches 44 px)
        constexpr int REACH = 44;
        const light_data::pool* p_end = light_data::POOLS + light_data::POOL_COUNT;
        const light_data::pool* p_it = bn::lower_bound(light_data::POOLS, p_end, view_y - REACH,
                [](const light_data::pool& a, int y) { return a.y < y; });

        for(; p_it != p_end && p_it->y < view_y + 160 + REACH; ++p_it)
        {
            const light_data::pool& p = *p_it;

            if(p.x > view_x - REACH && p.x < view_x + 240 + REACH)
            {
                pool(p.x, p.y, kind_of(p.radius), p.strength * on / 1000);
            }
        }
    }

    if(k > 0)
    {
        // the car's headlights (radius 18, 0.9)
        for(int i = 0; i < _beam_count; ++i)
        {
            pool(_beams[i][0], _beams[i][1], 1, 90 * k / 1000);
        }
    }

    _glows.shrink(glows);
    _pools.shrink(pools);
}

night_lights::~night_lights()
{
    _unshade();
}

int night_lights::_rand(int n)
{
    _seed = _seed * 1103515245 + 12345;
    return int((_seed >> 16) % unsigned(n));
}

// fireflies: Glowbugs blinking in the dark around Fletcher, each lit for 2.5 to 5.5 s while it drifts
void night_lights::_fireflies(int view_x, int view_y, int want)
{
    want = bn::min(want, int(MAX_FLIES));

    for(int i = 0; i < want; ++i)
    {
        fly& f = _flies[i];
        int sx = f.x / 16 - view_x, sy = f.y / 16 - view_y;

        if(f.t >= f.life || sx < -20 || sx > 260 || sy < -20 || sy > 180)
        {
            // a new one somewhere in view
            f.t = 0;
            f.life = 150 + _rand(180);
            f.x = (view_x + 10 + _rand(220)) * 16;
            f.y = (view_y + 10 + _rand(140)) * 16;
            f.vx = _rand(9) - 4;   // (about 14 and 10 px a second, either way)
            f.vy = _rand(7) - 3;
        }

        ++f.t;

        if(_rand(4) == 0)
        {
            f.vx = bn::clamp(f.vx + _rand(3) - 1, -6, 6);
            f.vy = bn::clamp(f.vy + _rand(3) - 1, -5, 5);
        }

        f.x += f.vx;
        f.y += f.vy;

        // how lit it is: up and down over its life, flickering (0..1000)
        int life = bn::degrees_lut_sin(f.t * 180 / f.life).data() >> 4;               // 0..256
        int flick = 141 + (115 * (bn::degrees_lut_sin((f.t * 5 * 360 / 60 + i * 57) % 360).data() >> 4)) / 256;
        int lit = bn::max(0, life) * flick * 1000 / (256 * 256);
        int frame = lit > 600 ? 0 : lit > 300 ? 1 : lit > 80 ? 2 : -1;

        if(i == _fly_sprites.size())
        {
            bn::optional<bn::sprite_ptr> s, w;

            if(sprite_room() && (! _fly_sprites.empty() || palette_room()))
            {
                s = bn::sprite_items::firefly.create_sprite_optional(0, 0);
                w = bn::sprite_items::firefly.create_sprite_optional(0, 0);
            }

            if(! s || ! w)
            {
                want = i;
                break;
            }

            s->set_z_order(-5);   // over the trees
            s->set_bg_priority(0);
            w->set_window_enabled(true);
            _fly_sprites.push_back(bn::move(*s));
            _fly_windows.push_back(bn::move(*w));
        }

        bn::sprite_ptr& s = _fly_sprites[i];
        bn::sprite_ptr& w = _fly_windows[i];
        s.set_visible(frame >= 0);
        w.set_visible(frame >= 0);

        if(frame >= 0)
        {
            s.set_tiles(bn::sprite_items::firefly.tiles_item(), frame);
            w.set_tiles(bn::sprite_items::firefly.tiles_item(), frame);
            s.set_position(f.x / 16 - view_x - 120, f.y / 16 - view_y - 80);
            w.set_position(s.position());
        }
    }

    _fly_sprites.shrink(want);
    _fly_windows.shrink(want);

    for(int i = want; i < MAX_FLIES; ++i)
    {
        _flies[i].life = 0;   // a new one next time it's wanted
    }
}

void night_lights::_unshade()
{
    _holes.clear();
    _hole_mats.clear();
    _quads.clear();
    _fly_sprites.clear();
    _fly_windows.clear();

    if(_shaded)
    {
        _shaded = false;
        bn::blending::set_fade_alpha(0);
        bn::window::sprites().restore();
        bn::window::outside().restore();
        bn::rect_window::internal().restore();
        bn::rect_window::external().restore();
    }
}

void night_lights::_shade(int view_x, int view_y, int player_x, int player_y, const forest& woods)
{
    if(! _light_tiles)
    {
        _light_tiles = bn::sprite_items::night_light.tiles_item().create_tiles_optional();

        if(! _light_tiles)
        {
            return;
        }
    }

    if(! _palettes[0])
    {
        if(! palette_room())
        {
            return;
        }

        _palettes[0] = bn::sprite_palette_ptr::create_new_optional(
            bn::sprite_palette_item(bn::span<const bn::color>(pool_colors[0], 16), bn::bpp_mode::BPP_4));

        if(! _palettes[0])
        {
            return;
        }
    }

    _shaded = true;
    bn::blending::set_black_fade_color();
    bn::blending::set_fade_alpha(bn::fixed(woods.shade) / 1000);
    // the shade everywhere but in the holes. The text box and the street sign are their own layers, which the fade
    // never touches, so the woods stay dark all around them (keeping a box clear lit the world beside and under it).
    bn::window::outside().set_show_blending(true);
    bn::window::sprites().set_show_blending(false);
    bn::rect_window ui_low = bn::rect_window::internal();
    bn::rect_window ui_high = bn::rect_window::external();
    ui_low.set_boundaries(80, -120, 80, 120);   // (empty)
    ui_high.set_boundaries(-80, -120, -80, 120);

    int holes = 0;

    // a hole of radius r at a world pixel
    auto hole = [&](int x, int y, int r)
    {
        x -= view_x;
        y -= view_y;

        if(x + r <= 0 || x - r >= 240 || y + r <= 0 || y - r >= 160 || holes == MAX_HOLES)
        {
            return;
        }

        if(holes == _holes.size())
        {
            if(! sprite_room())
            {
                return;
            }

            bn::optional<bn::sprite_ptr> s = bn::sprite_ptr::create_optional(
                0, 0, bn::sprite_shape_size(bn::sprite_shape::SQUARE, bn::sprite_size::HUGE), *_light_tiles, *_palettes[0]);
            bn::optional<bn::sprite_affine_mat_ptr> m = bn::sprite_affine_mat_ptr::create_optional();

            if(! s || ! m)
            {
                return;
            }

            s->set_window_enabled(true);
            s->set_z_order(Z_HOLE);   // (last in line: see Z_HOLE)
            s->set_affine_mat(*m);
            _holes.push_back(bn::move(*s));
            _hole_mats.push_back(bn::move(*m));
        }

        _hole_mats[holes].set_scale(bn::fixed(r) / 30);   // (the brush's last lit pixels are about 30 from its center)
        _holes[holes].set_position(x - 120, y - 80);
        ++holes;
    };

    // a fixed light's hole: four plain quarter circles (half the scanline cost of a doubled affine sprite)
    int quads = 0;
    auto quad_hole = [&](int x, int y, int r)
    {
        x -= view_x;
        y -= view_y;
        int frame = r <= 44 ? 0 : 1;

        for(int q = 0; q < 4; ++q)
        {
            bool left = q & 1, up = q & 2;
            int cx = x + (left ? -32 : 32), cy = y + (up ? -32 : 32);

            if(cx + 32 <= 0 || cx - 32 >= 240 || cy + 32 <= 0 || cy - 32 >= 160)
            {
                continue;
            }

            if(quads == _quads.size())
            {
                bn::optional<bn::sprite_ptr> s;

                if(quads < MAX_QUADS && sprite_room())
                {
                    s = bn::sprite_items::hole_quad.create_sprite_optional(0, 0, frame);
                }

                if(! s)
                {
                    return;
                }

                s->set_window_enabled(true);
                s->set_z_order(Z_HOLE);
                _quads.push_back(bn::move(*s));
            }

            bn::sprite_ptr& s = _quads[quads++];
            s.set_tiles(bn::sprite_items::hole_quad.tiles_item(), frame);
            s.set_horizontal_flip(left);
            s.set_vertical_flip(up);
            s.set_position(cx - 120, cy - 80);
        }
    };

    hole(player_x, player_y, woods.circle);

    if(woods.beam)
    {
        // the HEADLAMP's beam: a soft cone the way he faces, made of circles that grow as they go
        for(int i = 1; i <= 3; ++i)
        {
            hole(player_x + woods.beam_dx * (6 + 20 * i), player_y + 4 + woods.beam_dy * (6 + 20 * i), 10 + 6 * i);
        }
    }

    if(woods.cabin)
    {
        for(const auto& c : CABIN_LIGHTS)
        {
            quad_hole(c[0], c[1], c[2]);
        }

        for(int i = 0; i < 3; ++i)
        {
            if(woods.lanterns & (1 << i))
            {
                quad_hole(LANTERNS[i][0] * TILE + 11, (LANTERNS[i][1] - 1) * TILE + 12, 52);
            }
        }
    }

    _holes.shrink(holes);
    _hole_mats.shrink(holes);
    _quads.shrink(quads);
    _fireflies(view_x, view_y, woods.fireflies);
}
