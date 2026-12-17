#include "intro.h"

#include "bn_bg_palettes.h"
#include "bn_core.h"
#include "bn_fixed.h"
#include "bn_optional.h"
#include "bn_regular_bg_ptr.h"
#include "bn_sprite_affine_mat_ptr.h"
#include "bn_sprite_palettes.h"
#include "bn_sprite_ptr.h"
#include "bn_string_view.h"

#include "bn_regular_bg_items_intro_bg.h"
#include "bn_sprite_items_fletcher.h"
#include "bn_sprite_items_dad.h"
#include "bn_sprite_items_delaney.h"
#include "bn_sprite_items_net.h"

#include "audio_info.h"
#include "dialog.h"
#include "input.h"
#include "mon_art.h"
#include "mon_data.h"
#include "sound.h"

// A new game's intro, after the title screen and before Fletcher wakes up (the port's own: the web game starts
// in his room). Dad on a round platform welcomes you to the world of
// critters, a Critter Net pops open and out comes a Cottonhop, then he introduces Fletcher and Delaney, and
// Fletcher shrinks away into the game.

namespace
{
    constexpr int PLATFORM_Y = 104;   // tools/make_intro.py: the platform's middle
    constexpr int COTTONHOP = 3;      // MON_LIST

    struct stage
    {
        dialog& talk;
        bn::optional<bn::sprite_affine_mat_ptr> twice;

        void frame()
        {
            if(talk.open())
            {
                talk.update();
            }

            input::set_busy(talk.open());
            sound::update();
            bn::core::update();
            input::update();
        }

        void wait(int frames)
        {
            for(int i = 0; i < frames; ++i)
            {
                frame();
            }
        }

        void say(std::initializer_list<bn::string_view> lines)
        {
            talk.say(lines);

            while(talk.open())
            {
                frame();
            }
        }

        bool ask(const char* line)
        {
            talk.say(&line, 1, true);

            while(talk.open())
            {
                frame();
            }

            return talk.answer();
        }

        void fade(int from, int to)
        {
            int step = from < to ? 1 : -1;

            for(int f = from; f != to + step; f += step)
            {
                bn::bg_palettes::set_fade(bn::color(0, 0, 0), bn::fixed(f) / 16);
                bn::sprite_palettes::set_fade(bn::color(0, 0, 0), bn::fixed(f) / 16);
                frame();
            }
        }

        // someone standing on the platform at x (their 32x32 walk sheet's front frame, at twice the size)
        bn::sprite_ptr person(const bn::sprite_item& sheet, int x)
        {
            if(! twice)
            {
                twice = bn::sprite_affine_mat_ptr::create();
                twice->set_scale(2);
            }

            bn::sprite_ptr s = sheet.create_sprite(x - 120, PLATFORM_Y - 28 - 80, 0);
            s.set_affine_mat(*twice);
            s.set_bg_priority(1);
            return s;
        }

        // slide a sprite to x over the frames
        void slide(bn::sprite_ptr& s, int x, int frames)
        {
            bn::fixed from = s.x(), to = x - 120;

            for(int f = 1; f <= frames; ++f)
            {
                s.set_x(from + (to - from) * f / frames);
                frame();
            }
        }
    };
}

void run_intro(dialog& talk)
{
    stage st { talk, {} };
    bn::bg_palettes::set_fade(bn::color(0, 0, 0), 1);
    bn::sprite_palettes::set_fade(bn::color(0, 0, 0), 1);
    bn::regular_bg_ptr back = bn::regular_bg_items::intro_bg.create_bg(8, 48);
    back.set_priority(2);
    bn::sprite_ptr dad = st.person(bn::sprite_items::dad, 120);
    sound::want(audio_info::SONG_HOME);
    st.wait(20);
    st.fade(16, 0);
    st.wait(20);

    st.say({ "Hey there! It's so good to see you!", "Welcome to the world of CRITTERS!" });
    st.say({ "Everybody around here calls me Dad.", "Well... YOU call me Dad!" });
    st.say({ "This neighborhood is Fawn Drive, in Thistlewood, Bayshire.",
             "And it's full of amazing creatures called critters." });

    // Dad steps aside, and a Critter Net pops open
    st.slide(dad, 76, 20);
    bn::sprite_ptr net = bn::sprite_items::net.create_sprite(150 - 120, PLATFORM_Y - 60 - 80);
    net.set_bg_priority(1);

    for(int f = 0; f < 24; ++f)
    {
        // a little toss: up, then down onto the platform
        int t = f - 12;
        net.set_y(PLATFORM_Y - 30 - 80 - (144 - t * t) / 4);
        st.frame();
    }

    sound::play(sound::fx::SFX_SENDOUT);
    net.set_visible(false);
    const mon_data::mon& d = mon_data::MON_LIST[COTTONHOP];
    bn::sprite_ptr critter = mon_art::FRONT[d.art[d.phases ? d.phases - 1 : 0]]->create_sprite(156 - 120, PLATFORM_Y - 28 - 80);
    critter.set_bg_priority(1);
    bn::sprite_affine_mat_ptr pop = bn::sprite_affine_mat_ptr::create();
    critter.set_affine_mat(pop);

    for(int f = 1; f <= 12; ++f)
    {
        pop.set_scale(bn::fixed(f) / 8);   // (to 1.5: as big as Dad)
        st.frame();
    }

    st.wait(10);
    st.say({ "Like this little one! It's a COTTONHOP." });
    st.say({ "Critters live in the yards, the woods, the creek... all over the place!",
             "Some kids team up with a critter partner. They explore, train, and have friendly battles." });
    st.say({ "Me? I've loved critters ever since I was your age.", "I still tinker with critter gear in my workshop!" });

    // back into the net
    sound::play(sound::fx::SFX_RECALL);
    critter.set_affine_mat(pop);

    for(int f = 12; f >= 0; --f)
    {
        pop.set_scale(bn::max(bn::fixed(f) / 8, bn::fixed(0.05)));
        st.frame();
    }

    critter.set_visible(false);
    st.slide(dad, 120, 20);
    st.say({ "Now, let's see... Who do we have here?" });

    // Fletcher
    st.slide(dad, 260, 24);
    bn::sprite_ptr me = st.person(bn::sprite_items::fletcher, 260);
    st.slide(me, 120, 24);

    if(st.ask("Your name is FLETCHER, right?"))
    {
        st.say({ "That's what I thought! Nice to meet you, FLETCHER!" });
    }
    else
    {
        st.say({ "Ha! Nice try, buddy. You're FLETCHER!" });
    }

    // Delaney
    st.slide(me, -20, 24);
    bn::sprite_ptr del = st.person(bn::sprite_items::delaney, 260);
    st.slide(del, 120, 24);
    st.say({ "And this is your sister, DELANEY.", "She loves critters just as much as you do..." });
    st.say({ "...and she REALLY doesn't like losing to you!" });
    st.slide(del, 260, 24);
    st.slide(me, 120, 24);

    st.say({ "FLETCHER! Your very own critter adventure is about to begin!",
             "Friends, battles, and lots of critters are waiting out there.", "Let's go!" });

    // he shrinks away into the game, and it all fades out
    bn::sprite_affine_mat_ptr shrink = bn::sprite_affine_mat_ptr::create();
    me.set_affine_mat(shrink);

    for(int f = 0; f < 40; ++f)
    {
        shrink.set_scale(bn::max(bn::fixed(2) - bn::fixed(f) / 20, bn::fixed(0.05)));
        me.set_y(PLATFORM_Y - 28 - 80 + f / 2);
        st.frame();
    }

    me.set_visible(false);
    st.wait(10);
    st.fade(0, 16);
}
