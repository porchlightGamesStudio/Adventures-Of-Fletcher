#include "opening.h"

#include "bn_bg_palettes.h"
#include "bn_core.h"
#include "bn_fixed.h"
#include "bn_math.h"
#include "bn_optional.h"
#include "bn_bg_palette_ptr.h"
#include "bn_sprite_palette_ptr.h"
#include "bn_regular_bg_ptr.h"
#include "bn_sprite_affine_mat_ptr.h"
#include "bn_sprite_palettes.h"
#include "bn_sprite_ptr.h"
#include "bn_sprite_text_generator.h"
#include "bn_vector.h"

#include "bn_regular_bg_items_opening_grass.h"
#include "bn_regular_bg_items_opening_cabin.h"
#include "bn_regular_bg_items_opening_logo.h"
#include "bn_regular_bg_items_opening_sky.h"
#include "bn_regular_bg_items_title_press.h"
#include "bn_sprite_items_fletcher_run.h"
#include "bn_sprite_items_mb_pepper_adult.h"
#include "bn_sprite_items_opening_eagle.h"
#include "bn_sprite_items_mf_yipyote.h"
#include "bn_sprite_items_opening_lamp.h"

#include "audio_info.h"
#include "fonts.h"
#include "input.h"
#include "sound.h"

// The boot-up opening (an attract sequence before the title): a studio card
// (a porch light flickering on outside a cabin), a night run through tall grass with Pepper, Pepper facing off with a wild
// Yipyote, the Libertalon flying past the moon, then PRESS START. A or START skips ahead to PRESS START, and
// sitting on PRESS START for a while plays the opening again.

namespace
{
    constexpr bn::color rgb(int r, int g, int b)
    {
        return bn::color(r >> 3, g >> 3, b >> 3);
    }

    constexpr bn::color BLACK(0, 0, 0);
    constexpr bn::color WHITE(31, 31, 31);

#define FILL(name, back, fore) \
    constexpr bn::color name##_COLORS[16] = { back, fore, fore, fore, fore, fore, fore, fore, fore, fore, fore, fore, back, fore, fore, fore }; \
    constexpr bn::sprite_palette_item name(name##_COLORS, bn::bpp_mode::BPP_4);

    FILL(SUB_PAL, rgb(0x20, 0x14, 0x0a), rgb(0xe8, 0xc8, 0x88))           // "presents" under the sign
    FILL(PRESS_PAL, rgb(12, 20, 40), rgb(0xf8, 0xf4, 0xe8))               // PRESS START on the title's wash
    FILL(NOTE_PAL, rgb(12, 20, 40), rgb(0x9a, 0xa0, 0xc3))
#undef FILL

    constexpr int LAMP_X = 120, LAMP_Y = 12 + 16;   // tools/make_opening.py: the lantern's middle
    constexpr int PRESS_Y = 85 + 16 - 8;   // tools/make_opening.py: the menu box's middle, less half a line
    constexpr int IDLE_FRAMES = 60 * 30;   // PRESS START this long with no press: the opening plays again

    struct skipped {};

    struct player
    {
        bool skip = false;

        // one frame; A or START skips the rest of the opening
        void frame()
        {
            input::set_busy(false);
            sound::update();
            bn::core::update();
            input::update();

            if(input::a_pressed() || input::start_pressed())
            {
                skip = true;
            }
        }

        // false once skipped
        bool wait(int frames)
        {
            for(int i = 0; i < frames && ! skip; ++i)
            {
                frame();
            }

            return ! skip;
        }

        static void set_fade(bn::color c, bn::fixed k)
        {
            bn::bg_palettes::set_fade(c, k);
            bn::sprite_palettes::set_fade(c, k);
        }

        // fade between from and to (0..16) with color c
        bool fade(bn::color c, int from, int to, int frames = 16)
        {
            for(int f = 0; f <= frames && ! skip; ++f)
            {
                set_fade(c, bn::fixed(from) / 16 + bn::fixed(to - from) * f / (16 * frames));
                frame();
            }

            return ! skip;
        }
    };

    // 1: the studio card. In the dark, a porch light flickers on outside a log cabin: the cabin shows faintly in
    // its glow, and under the lamp the studio's sign lights up.
    bool studio(player& p)
    {
        player::set_fade(BLACK, 0);
        bn::bg_palettes::set_transparent_color(BLACK);
        sound::want(sound::NO_SONG);

        bn::regular_bg_ptr cabin = bn::regular_bg_items::opening_cabin.create_bg(8, 48);
        cabin.set_priority(3);
        bn::regular_bg_ptr sign = bn::regular_bg_items::opening_logo.create_bg(8, 48);
        sign.set_priority(2);
        bn::sprite_ptr lamp = bn::sprite_items::opening_lamp.create_sprite(LAMP_X - 120, LAMP_Y - 80, 0);
        lamp.set_bg_priority(1);
        bn::bg_palette_ptr cabin_pal = cabin.palette();
        bn::bg_palette_ptr sign_pal = sign.palette();
        bn::sprite_palette_ptr lamp_pal = lamp.palette();

        // how lit each part is (0 dark, 1 full)
        auto light = [&](bn::fixed wall, bn::fixed board, bool on)
        {
            cabin_pal.set_fade(BLACK, 1 - wall);
            sign_pal.set_fade(BLACK, 1 - board);
            lamp.set_tiles(bn::sprite_items::opening_lamp.tiles_item(), on ? 1 : 0);
            lamp_pal.set_fade(BLACK, on ? bn::fixed(0) : bn::fixed(0.92));
        };

        light(0, 0, false);

        if(! p.wait(50))
        {
            return false;
        }

        // click... it sputters, catches, and stays on
        sound::play(sound::fx::SFX_CLANK);
        constexpr int FLICKER[] = { 4, 7, 3, 3, 2, 14, 5 };   // frames on, off, on, off...

        for(int i = 0; i < int(sizeof(FLICKER) / sizeof(FLICKER[0])) && ! p.skip; ++i)
        {
            bool on = i % 2 == 0;

            if(on)
            {
                sound::play(sound::fx::SFX_BLIP);
            }

            light(on ? bn::fixed(0.5) : bn::fixed(0), on ? bn::fixed(0.25) : bn::fixed(0), on);
            p.wait(FLICKER[i]);
        }

        if(p.skip)
        {
            return false;
        }

        // steady: the cabin settles to a faint glow, and the sign comes up bright
        sound::play(sound::fx::SFX_WHIRR);

        for(int f = 0; f <= 50 && ! p.skip; ++f)
        {
            bn::fixed k = bn::fixed(f) / 50;
            light(bn::fixed(0.5) - k / 10, bn::fixed(0.25) + k * bn::fixed(0.75), true);
            p.frame();
        }

        bn::sprite_text_generator gen(fonts::FONT_SMALL);
        gen.set_palette_item(SUB_PAL);
        gen.set_center_alignment();
        bn::vector<bn::sprite_ptr, 8> words;
        gen.generate(0, 112 - 80, "presents", words);

        if(! p.wait(140))
        {
            return false;
        }

        bool done = p.fade(BLACK, 0, 16, 30);
        cabin_pal.set_fade(BLACK, 0);
        sign_pal.set_fade(BLACK, 0);
        return done;
    }

    // 2: a night run through the tall grass, Fletcher and Pepper side by side
    bool night_run(player& p)
    {
        bn::regular_bg_ptr sky = bn::regular_bg_items::opening_sky.create_bg(8, 48);
        sky.set_priority(3);
        bn::regular_bg_ptr grass = bn::regular_bg_items::opening_grass.create_bg(8, 48);
        grass.set_priority(0);
        sound::want(audio_info::SONG_BOSS);

        bn::sprite_affine_mat_ptr twice = bn::sprite_affine_mat_ptr::create();
        twice.set_scale(2);
        bn::sprite_ptr boy = bn::sprite_items::fletcher_run.create_sprite(-160, 120 - 80 - 24, 9);
        boy.set_affine_mat(twice);
        boy.set_bg_priority(1);
        bn::sprite_affine_mat_ptr half = bn::sprite_affine_mat_ptr::create();
        half.set_scale(bn::fixed(1.5));
        bn::sprite_ptr dog = bn::sprite_items::mb_pepper_adult.create_sprite(-200, 132 - 80 - 24);
        dog.set_affine_mat(half);
        dog.set_bg_priority(1);

        constexpr int CYCLE[4] = { 9, 10, 9, 11 };
        bn::fixed scroll = 0;

        for(int f = 0; f < 260 && ! p.skip; ++f)
        {
            if(f <= 16)
            {
                player::set_fade(BLACK, bn::fixed(16 - f) / 16);
            }

            // the field rushes past; they run in from the left and hold the middle
            scroll += f < 200 ? 4 : 4 + (f - 200) / 6;
            grass.set_x(8 - scroll.integer() % 256);
            sky.set_x(8 - (scroll / 8).integer() % 256);
            bn::fixed in = bn::min(bn::fixed(f) / 70, bn::fixed(1));
            bn::fixed ease = in * (2 - in);
            int bob = (f / 4) % 2;
            boy.set_tiles(bn::sprite_items::fletcher_run.tiles_item(), CYCLE[(f / 5) % 4]);
            boy.set_position(-160 + 180 * ease + (f > 200 ? (f - 200) * 3 : 0), 120 - 80 - 24 - bob * 2);
            dog.set_position(-200 + 150 * ease + (f > 200 ? (f - 200) * 3 : 0), 134 - 80 - 24 - ((f / 3) % 2) * 3);
            p.frame();
        }

        return p.fade(WHITE, 0, 16, 10);
    }

    // 3: a wild Yipyote jumps out, Pepper squares up, and they charge
    bool face_off(player& p)
    {
        bn::regular_bg_ptr sky = bn::regular_bg_items::opening_sky.create_bg(8, 48);
        sky.set_priority(3);
        bn::regular_bg_ptr grass = bn::regular_bg_items::opening_grass.create_bg(8 + 100, 48 - 8);
        grass.set_priority(0);

        bn::sprite_affine_mat_ptr foe_mat = bn::sprite_affine_mat_ptr::create();
        foe_mat.set_scale(2);
        bn::sprite_affine_mat_ptr mine_mat = bn::sprite_affine_mat_ptr::create();
        mine_mat.set_scale(2);
        constexpr int FOE_X = 172 - 120, FOE_Y = 54 - 80, MINE_X = 66 - 120, MINE_Y = 112 - 80;
        bn::sprite_ptr foe = bn::sprite_items::mf_yipyote.create_sprite(FOE_X + 200, FOE_Y);
        foe.set_affine_mat(foe_mat);
        foe.set_bg_priority(1);
        bn::sprite_ptr mine = bn::sprite_items::mb_pepper_adult.create_sprite(MINE_X - 200, MINE_Y);
        mine.set_affine_mat(mine_mat);
        mine.set_bg_priority(0);   // in front of the grass

        if(! p.fade(WHITE, 16, 0, 12))
        {
            return false;
        }

        // they slide in from the two sides, like a battle starting
        sound::play(sound::fx::SFX_ENCOUNTER);

        for(int f = 1; f <= 40 && ! p.skip; ++f)
        {
            bn::fixed k = bn::fixed(f) / 40;
            k = k * (2 - k);
            foe.set_x(FOE_X + 200 - 200 * k);
            mine.set_x(MINE_X - 200 + 200 * k);
            p.frame();
        }

        if(! p.wait(30))
        {
            return false;
        }

        // the Yipyote howls: a stretch up and a shake
        sound::play(sound::fx::SFX_WHISTLE);

        for(int f = 0; f < 40 && ! p.skip; ++f)
        {
            bn::fixed up = f < 20 ? bn::fixed(f) / 20 : bn::fixed(40 - f) / 20;
            foe_mat.set_vertical_scale(2 + up / 4);
            foe_mat.set_horizontal_scale(2 - up / 8);
            foe.set_position(FOE_X + ((f / 2) % 2 ? 2 : -2) * (f < 30), FOE_Y - up * 6);
            p.frame();
        }

        foe_mat.set_scale(2);
        foe.set_position(FOE_X, FOE_Y);

        if(! p.wait(20))
        {
            return false;
        }

        // Pepper crouches...
        sound::play(sound::fx::SFX_STAT_UP);

        for(int f = 0; f < 30 && ! p.skip; ++f)
        {
            bn::fixed k = bn::min(bn::fixed(f) / 12, bn::fixed(1));
            mine_mat.set_vertical_scale(2 - k / 3);
            mine_mat.set_horizontal_scale(2 + k / 6);
            mine.set_y(MINE_Y + k * 8 + ((f / 3) % 2 && f > 14 ? 1 : 0));
            p.frame();
        }

        if(! p.wait(16))
        {
            return false;
        }

        // ...and they leap at each other
        mine_mat.set_scale(2);
        sound::play(sound::fx::SFX_RUN);

        for(int f = 1; f <= 14 && ! p.skip; ++f)
        {
            bn::fixed k = bn::fixed(f) / 14;
            mine.set_position(MINE_X + (FOE_X - MINE_X) * k / 2, MINE_Y + (FOE_Y - MINE_Y) * k / 2 - k * (1 - k) * 60);
            foe.set_position(FOE_X - (FOE_X - MINE_X) * k / 2, FOE_Y - (FOE_Y - MINE_Y) * k / 2 - k * (1 - k) * 40);
            p.frame();
        }

        if(p.skip)
        {
            return false;
        }

        sound::play(sound::fx::SFX_HIT_SUPER);
        return p.fade(WHITE, 0, 16, 4) && p.wait(20);
    }

    // 4: the Libertalon sweeps past the moon
    bool legend(player& p)
    {
        bn::regular_bg_ptr sky = bn::regular_bg_items::opening_sky.create_bg(8, 48);
        sky.set_priority(3);
        bn::sprite_affine_mat_ptr mat = bn::sprite_affine_mat_ptr::create();
        mat.set_scale(bn::fixed(0.4));
        bn::sprite_ptr bird = bn::sprite_items::opening_eagle.create_sprite(-160, 40, 0);
        bird.set_affine_mat(mat);
        bird.set_bg_priority(1);

        if(! p.fade(WHITE, 16, 0, 24))
        {
            return false;
        }

        sound::play(sound::fx::SFX_TRAINER);
        constexpr int FLY = 150;

        for(int f = 1; f <= FLY && ! p.skip; ++f)
        {
            // low on the left, up across the moon (screen 184, 24), growing as it comes closer
            bn::fixed k = bn::fixed(f) / FLY;
            bird.set_position(-160 + 340 * k, 40 - 100 * k + bn::degrees_lut_sin((f * 540 / FLY) % 360) * 6);
            mat.set_scale(bn::fixed(0.4) + k * bn::fixed(1.2));
            bird.set_tiles(bn::sprite_items::opening_eagle.tiles_item(), (f / 10) % 2);   // flapping
            p.frame();
        }

        if(p.skip)
        {
            return false;
        }

        return p.fade(WHITE, 0, 16, 20);
    }
}

bool run_press_start()
{
    player p;
    bn::regular_bg_ptr back = bn::regular_bg_items::title_press.create_bg(0, 0);
    back.set_priority(3);
    bn::sprite_text_generator gen(fonts::FONT_NORMAL);
    gen.set_center_alignment();
    gen.set_palette_item(PRESS_PAL);
    bn::vector<bn::sprite_ptr, 8> press;
    gen.generate(0, PRESS_Y + 8 - 80, "PRESS START", press);
    bn::sprite_text_generator small(fonts::FONT_SMALL);
    small.set_center_alignment();
    small.set_palette_item(NOTE_PAL);
    bn::vector<bn::sprite_ptr, 16> note;
    small.generate(0, 150 - 80, "2026 Porchlight Games Studio", note);

    // in from the white of the opening's last flash (or from black after a reset)
    bn::color from = bn::bg_palettes::fade_color();
    int start = bn::bg_palettes::fade_intensity() > 0 ? 16 : 0;

    for(int f = 0; f <= 24; ++f)
    {
        player::set_fade(from, bn::fixed(start) / 16 * (24 - f) / 24);
        input::set_busy(true);
        sound::update();
        bn::core::update();
        input::update();
    }

    for(int f = 0; f < IDLE_FRAMES; ++f)
    {
        bool on = (f / 32) % 2 == 0;

        for(bn::sprite_ptr& s : press)
        {
            s.set_visible(on);
        }

        input::set_busy(false);
        sound::update();
        bn::core::update();
        input::update();

        if(input::a_pressed() || input::start_pressed())
        {
            sound::play(sound::fx::SFX_SELECT);

            for(int g = 0; g < 24; ++g)
            {
                for(bn::sprite_ptr& s : press)
                {
                    s.set_visible((g / 3) % 2 == 0);
                }

                sound::update();
                bn::core::update();
            }

            sound::want(sound::NO_SONG);   // the title's menu is quiet, as in the web game
            p.fade(BLACK, 0, 16, 16);
            input::update();
            return true;
        }
    }

    p.fade(BLACK, 0, 16, 30);
    return false;
}

void run_opening()
{
    player p;
    bool all = studio(p) && night_run(p) && face_off(p) && legend(p);

    if(! all)
    {
        // skipped: a quick flash to the title
        player::set_fade(WHITE, 1);
    }

    input::update();
}

void run_boot()
{
    while(true)
    {
        run_opening();

        if(run_press_start())
        {
            return;
        }
    }
}
