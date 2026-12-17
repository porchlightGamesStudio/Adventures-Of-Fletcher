#include "title.h"
#include "party.h"

#include "bn_core.h"
#include "bn_bg_palettes.h"
#include "bn_sprite_palettes.h"
#include "bn_color.h"
#include "bn_fixed.h"
#include "bn_optional.h"
#include "bn_regular_bg_ptr.h"
#include "bn_sprite_ptr.h"
#include "bn_sprite_palette_item.h"
#include "bn_sprite_text_generator.h"
#include "bn_string.h"
#include "bn_vector.h"

#include "bn_regular_bg_items_title_main1.h"
#include "bn_regular_bg_items_title_main2.h"
#include "bn_regular_bg_items_title_main3.h"
#include "bn_regular_bg_items_title_slots.h"
#include "bn_regular_bg_items_title_confirm.h"
#include "bn_sprite_items_choice_cursor.h"

#include "fonts.h"
#include "input.h"
#include "mon_art.h"
#include "story.h"
#include "title_layout.h"
#include "sound.h"

namespace
{
    constexpr bn::color rgb(int r, int g, int b)
    {
        return bn::color(r >> 3, g >> 3, b >> 3);
    }

    // Butano's fonts: glyphs in color 14, outline in 12 (the color behind the text)
    constexpr bn::color CREAM = rgb(0xf8, 0xf4, 0xe8);
    constexpr bn::color INK = rgb(0x2a, 0x2a, 0x33);
    constexpr bn::color DIM = rgb(0x9a, 0xa0, 0xc3);      // .t-sub on the menu: --muted
    constexpr bn::color FAINT = rgb(0xb8, 0xb8, 0xc0);    // a slot that can't be picked (.off)
    constexpr bn::color WASH = rgb(26, 44, 75);           // behind the heading
    constexpr bn::color LIGHT = rgb(0xe9, 0xeb, 0xf5);    // --ink
    constexpr bn::color MUTED = rgb(0x9a, 0xa0, 0xc3);    // --muted
    constexpr bn::color DANGER = rgb(0xff, 0x9a, 0x8a);   // .title.danger .t-head

#define FILL(name, back, fore) \
    constexpr bn::color name##_COLORS[16] = { back, fore, fore, fore, fore, fore, fore, fore, fore, fore, fore, fore, back, fore, fore, fore }; \
    constexpr bn::sprite_palette_item name(name##_COLORS, bn::bpp_mode::BPP_4);

    // (the second color is the text's drop shadow: fonts.h color 12)
    FILL(INK_PAL, rgb(0xd8, 0xd2, 0xc4), INK)
    FILL(SUB_PAL, rgb(0xdc, 0xd8, 0xd0), rgb(0x6a, 0x70, 0x90))
    FILL(OFF_PAL, CREAM, FAINT)
    FILL(HEAD_PAL, rgb(12, 20, 40), LIGHT)
    FILL(DANGER_PAL, rgb(12, 20, 40), DANGER)
    FILL(NOTE_PAL, rgb(12, 20, 40), MUTED)
#undef FILL

    using text_sprites = bn::vector<bn::sprite_ptr, 64>;

    enum page { MAIN, LOAD, FULL, CONFIRM };
    enum act { ACT_CONTINUE, ACT_NEW, ACT_LOAD, ACT_SLOT, ACT_NO, ACT_YES };

    struct item
    {
        int act;
        int slot = 0;
        bool off = false;
    };

    // slotTime(): H:MM of play
    bn::string<16> play_time(uint32_t frames)
    {
        int minutes = int(frames / 3600);
        bn::string<16> s = bn::to_string<8>(minutes / 60);
        s += ':';
        if(minutes % 60 < 10)
        {
            s += '0';
        }
        s += bn::to_string<4>(minutes % 60);
        return s;
    }

    class title
    {

    public:
        title() :
            _big(fonts::FONT_NORMAL),
            _small(fonts::FONT_SMALL),
            _cursor(bn::sprite_items::choice_cursor.create_sprite(0, 0))
        {
            _big.set_left_alignment();
            _small.set_left_alignment();
            _cursor.set_bg_priority(0);

            for(int s = 0; s < save::SLOTS; ++s)
            {
                _slots[s] = save::peek(s);
            }
        }

        int run(save::place& where);

    private:
        bn::sprite_text_generator _big;
        bn::sprite_text_generator _small;
        bn::sprite_ptr _cursor;
        bn::optional<bn::regular_bg_ptr> _bg;
        text_sprites _text;
        bn::vector<bn::sprite_ptr, 3> _icons;
        save::summary _slots[save::SLOTS];
        int _page = MAIN;
        int _cur = 0;
        bool _bad = false;   // the last CONTINUE or LOAD couldn't read its slot

        // CONTINUE / LOAD: false (with a note on the main page) if the slot can't be read
        bool load_slot(int slot, save::place& where)
        {
            if(save::load(slot, where))
            {
                return true;
            }

            sound::play(sound::fx::SFX_BUMP);
            _bad = true;

            for(int s = 0; s < save::SLOTS; ++s)
            {
                _slots[s] = save::peek(s);
            }

            _page = MAIN;
            _cur = 0;
            render();
            return false;
        }
        int _del = 0;
        int _bg_kind = -1;

        bool any() const
        {
            return _slots[0].used || _slots[1].used || _slots[2].used;
        }

        bn::vector<item, 3> items() const
        {
            bn::vector<item, 3> out;

            if(_page == MAIN)
            {
                if(_slots[save::current()].used)
                {
                    out.push_back({ ACT_CONTINUE });
                }

                out.push_back({ ACT_NEW });

                if(any())
                {
                    out.push_back({ ACT_LOAD });
                }
            }
            else if(_page == LOAD || _page == FULL)
            {
                for(int s = 0; s < save::SLOTS; ++s)
                {
                    out.push_back({ ACT_SLOT, s, _page == LOAD && ! _slots[s].used });
                }
            }
            else
            {
                out.push_back({ ACT_NO });
                out.push_back({ ACT_YES });
            }

            return out;
        }

        void text(int x, int y, const bn::string_view& s, const bn::sprite_palette_item& pal, bool big)
        {
            bn::sprite_text_generator& gen = big ? _big : _small;
            gen.set_palette_item(pal);
            gen.set_bg_priority(0);
            gen.generate_top_left(x, y, s, _text);
        }

        void text_center(int y, const bn::string_view& s, const bn::sprite_palette_item& pal, bool big)
        {
            bn::sprite_text_generator& gen = big ? _big : _small;
            text((240 - gen.width(s)) / 2, y, s, pal, big);
        }

        void set_bg(int kind)
        {
            if(kind == _bg_kind)
            {
                return;
            }

            _bg_kind = kind;
            _bg.reset();

            switch(kind)
            {
            case 1:
                _bg = bn::regular_bg_items::title_main1.create_bg(0, 0);
                break;
            case 2:
                _bg = bn::regular_bg_items::title_main2.create_bg(0, 0);
                break;
            case 3:
                _bg = bn::regular_bg_items::title_main3.create_bg(0, 0);
                break;
            case 4:
                _bg = bn::regular_bg_items::title_slots.create_bg(0, 0);
                break;
            default:
                _bg = bn::regular_bg_items::title_confirm.create_bg(0, 0);
                break;
            }

            _bg->set_priority(3);
        }

        void render();
        void move(int d);
        // returns true once a game is picked
        bool choose(save::place& where, bool& fresh);
    };

    void title::render()
    {
        _text.clear();
        _icons.clear();
        bn::vector<item, 3> list = items();

        if(_cur < list.size() && list[_cur].off)
        {
            for(int i = 0; i < list.size(); ++i)
            {
                if(! list[i].off)
                {
                    _cur = i;
                    break;
                }
            }
        }

        int cursor_x = 0, cursor_y = 0;

        if(_page == MAIN)
        {
            set_bg(list.size());
            const title_layout::box& b = list.size() == 1 ? title_layout::MAIN1 :
                                         list.size() == 2 ? title_layout::MAIN2 : title_layout::MAIN3;

            for(int i = 0; i < list.size(); ++i)
            {
                int y = b.y0 + 8 + i * 16;
                const char* name = list[i].act == ACT_CONTINUE ? "CONTINUE" : list[i].act == ACT_NEW ? "NEW GAME" : "LOAD GAME";
                text(b.x0 + 20, y, name, INK_PAL, true);

                if(list[i].act == ACT_CONTINUE)
                {
                    bn::string<16> sub = "Slot ";
                    sub += char('1' + save::current());
                    text(b.x1 - 9 - _small.width(sub), y + 5, sub, SUB_PAL, false);
                }

                if(i == _cur)
                {
                    cursor_x = b.x0 + 10;
                    cursor_y = y + 4;
                }
            }

            if(_bad)
            {
                text_center(150, "That save couldn't be read.", DANGER_PAL, false);
            }
        }
        else if(_page == LOAD || _page == FULL)
        {
            set_bg(4);
            const title_layout::box& b = title_layout::SLOTS;
            text_center(8, _page == LOAD ? "LOAD GAME" : "ALL 3 SLOTS ARE FULL", _page == LOAD ? HEAD_PAL : DANGER_PAL, true);

            if(_page == FULL)
            {
                text_center(24, "Pick a save to delete for the new game.", NOTE_PAL, false);
            }

            for(int i = 0; i < list.size(); ++i)
            {
                const save::summary& s = _slots[list[i].slot];
                int y = b.y0 + 5 + i * 26;
                const bn::sprite_palette_item& name_pal = list[i].off ? OFF_PAL : INK_PAL;
                bn::string<16> name = "SLOT ";
                name += char('1' + list[i].slot);
                text(b.x0 + 20, y + 5, name, name_pal, true);

                if(! s.used)
                {
                    text(b.x0 + 96, y + 9, "Empty", list[i].off ? OFF_PAL : SUB_PAL, false);
                }
                else
                {
                    if(s.lead_species >= 0)
                    {
                        bn::sprite_ptr icon = mon_art::FRONT[s.lead_art]->create_sprite(b.x0 + 80 - 120, y + 13 - 80);
                        icon.set_scale(bn::fixed(0.5));
                        icon.set_bg_priority(0);
                        _icons.push_back(bn::move(icon));
                    }

                    bn::string<40> line = bn::to_string<4>(s.badges);
                    line += s.badges == 1 ? " badge, " : " badges, ";
                    line += bn::to_string<4>(s.caught);
                    line += " caught";
                    text(b.x0 + 96, y + 4, line, SUB_PAL, false);
                    line = "Day ";
                    line += bn::to_string<6>(s.day);
                    line += ", ";
                    line += play_time(s.play_frames);
                    text(b.x0 + 96, y + 14, line, SUB_PAL, false);
                }

                if(i == _cur)
                {
                    cursor_x = b.x0 + 10;
                    cursor_y = y + 9;
                }
            }

            text_center(b.y1 + 8, "B: Back", NOTE_PAL, false);
        }
        else
        {
            set_bg(5);
            const title_layout::box& b = title_layout::CONFIRM;
            text_center(22, "DELETE A SAVE?", DANGER_PAL, true);
            text_center(42, "Its critters, badges and Field Guide", NOTE_PAL, false);
            text_center(52, "will be gone for good.", NOTE_PAL, false);

            for(int i = 0; i < list.size(); ++i)
            {
                int y = b.y0 + 8 + i * 16;
                bn::string<24> name = "NO, KEEP IT";

                if(list[i].act == ACT_YES)
                {
                    name = "YES, DELETE SLOT ";
                    name += char('1' + _del);
                }

                text(b.x0 + 20, y, name, INK_PAL, true);

                if(i == _cur)
                {
                    cursor_x = b.x0 + 10;
                    cursor_y = y + 4;
                }
            }

            text_center(b.y1 + 8, "B: Back", NOTE_PAL, false);
        }

        _cursor.set_position(cursor_x + 4 - 120, cursor_y + 4 - 80);
    }

    void title::move(int d)
    {
        bn::vector<item, 3> list = items();
        int i = _cur;

        for(int t = 0; t < list.size(); ++t)
        {
            i = (i + d + list.size()) % list.size();

            if(! list[i].off)
            {
                break;
            }
        }

        if(i != _cur)
        {
            _cur = i;
            sound::play(sound::fx::SFX_MOVE);
            render();
        }
    }

    bool title::choose(save::place& where, bool& fresh)
    {
        bn::vector<item, 3> list = items();
        const item& it = list[_cur];

        if(it.off)
        {
            return false;
        }

        sound::play(sound::fx::SFX_SELECT);

        auto new_game_in = [&](int slot)
        {
            save::use(slot);
            new_game();
            fresh = true;
            return true;
        };

        switch(it.act)
        {
        case ACT_CONTINUE:
            fresh = false;
            return load_slot(save::current(), where);

        case ACT_NEW:
            if(! _slots[save::current()].used)
            {
                return new_game_in(save::current());
            }

            for(int s = 0; s < save::SLOTS; ++s)
            {
                if(! _slots[s].used)
                {
                    return new_game_in(s);
                }
            }

            _page = FULL;
            _cur = 0;
            break;

        case ACT_LOAD:
            _page = LOAD;
            _cur = save::current();
            break;

        case ACT_SLOT:
            if(_page == LOAD)
            {
                save::use(it.slot);
                fresh = false;
                return load_slot(it.slot, where);
            }

            _del = it.slot;
            _page = CONFIRM;
            _cur = 0;
            break;

        case ACT_NO:
            _page = FULL;
            _cur = _del;
            break;

        default:
            save::erase(_del);
            _slots[_del] = save::summary();
            return new_game_in(_del);
        }

        render();
        return false;
    }

    int title::run(save::place& where)
    {
        render();
        bool fresh = false;

        for(int f = 16; f >= 0; --f)
        {
            bn::bg_palettes::set_fade(bn::color(0, 0, 0), bn::fixed(f) / 16);
            bn::sprite_palettes::set_fade(bn::color(0, 0, 0), bn::fixed(f) / 16);
            input::set_busy(true);
            sound::update();
            bn::core::update();
            input::update();
        }

        while(true)
        {
            input::set_busy(false);
            sound::update();
            bn::core::update();
            input::update();
            (void) rules_rng().get();   // stir the rules' dice: how long the title waits is up to the player

            if(input::up_pressed())
            {
                move(-1);
            }
            else if(input::down_pressed())
            {
                move(1);
            }
            else if(input::a_pressed() || input::start_pressed())
            {
                if(choose(where, fresh))
                {
                    break;
                }
            }
            else if(input::b_pressed() && _page != MAIN)
            {
                sound::play(sound::fx::SFX_BACK);

                if(_page == CONFIRM)
                {
                    _page = FULL;
                    _cur = _del;
                }
                else
                {
                    _page = MAIN;
                    _cur = 0;
                }

                render();
            }
        }

        for(int f = 0; f <= 16; ++f)
        {
            bn::bg_palettes::set_fade(bn::color(0, 0, 0), bn::fixed(f) / 16);
            bn::sprite_palettes::set_fade(bn::color(0, 0, 0), bn::fixed(f) / 16);
            input::set_busy(true);
            sound::update();
            bn::core::update();
            input::update();
        }

        return fresh;
    }
}

bool run_title(save::place& where)
{
    title t;
    return t.run(where);
}
