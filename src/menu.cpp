#include "menu.h"
#include "battle.h"

#include <new>

#include "bn_common.h"

#include "bn_core.h"
#include "bn_bg_palette_ptr.h"
#include "bn_bg_palette_item.h"
#include "bn_color.h"
#include "bn_fixed.h"
#include "bn_optional.h"
#include "bn_regular_bg_map_cell.h"
#include "bn_regular_bg_map_ptr.h"
#include "bn_regular_bg_ptr.h"
#include "bn_regular_bg_tiles_ptr.h"
#include "bn_size.h"
#include "bn_span.h"
#include "bn_sprite_font.h"
#include "bn_sprite_palette_item.h"
#include "bn_sprite_ptr.h"
#include "bn_sprite_affine_mat_ptr.h"
#include "bn_bg_palettes.h"
#include "bn_sprite_text_generator.h"
#include "bn_string.h"
#include "bn_tile.h"
#include "bn_vector.h"

#include "bn_sprite_items_choice_cursor.h"
#include "bn_sprite_items_fletcher.h"
#include "bn_sprite_items_menu_list.h"
#include "bn_sprite_items_map_pins.h"
#include "bn_regular_bg_items_town_map.h"
#include "bn_rect_window.h"
#include "bn_regular_bg_map_cell_info.h"
#include "encounters.h"
#include "bn_window.h"

#include "fonts.h"
#include "dialog.h"
#include "encounters.h"
#include "input.h"
#include "menu_gfx.h"
#include "menu_tiles_bin.h"
#include "mon_art.h"
#include "mon_icons.h"
#include "mon_data.h"
#include "item_points.h"
#include "party.h"
#include "save.h"
#include "story.h"
#include "sound.h"
#include "trainers.h"

namespace
{
    using namespace mon_data;

    // the port's text fonts (tools/make_fonts.py)
    constexpr const bn::sprite_font& FONT_SMALL = fonts::FONT_SMALL;
    constexpr const bn::sprite_font& FONT_BIG = fonts::FONT_NORMAL;

    constexpr bn::color rgb(int r, int g, int b)
    {
        return bn::color(r >> 3, g >> 3, b >> 3);
    }

    // color 0 (transparent) is the dialog's cream so the same colors share one sprite palette everywhere
    // fonts.h: ink in color 1 and a drop shadow in 12 (light on the cream panels, dark under white text)
#define TEXT_COLOR(name, c, s) \
    constexpr bn::color name##_COLORS[16] = { rgb(0xf8, 0xf4, 0xe8), c, c, c, c, c, c, c, c, c, c, c, s, c, c, c }; \
    constexpr bn::sprite_palette_item name(name##_COLORS, bn::bpp_mode::BPP_4);

    TEXT_COLOR(INK, rgb(0x2a, 0x2a, 0x33), rgb(0xd8, 0xd2, 0xc4))       // --banner-ink
    TEXT_COLOR(MUTED, rgb(0x6a, 0x70, 0x90), rgb(0xdc, 0xd8, 0xd0))     // .t-sub, .kv dt, empty slots
    TEXT_COLOR(WHITE, rgb(0xff, 0xff, 0xff), rgb(0x40, 0x40, 0x50))     // headers and the help bar
    TEXT_COLOR(RED, rgb(0xd0, 0x48, 0x48), rgb(0xe8, 0xd0, 0xc8))       // .tab.on
    TEXT_COLOR(YELLOW, rgb(0xff, 0xe2, 0x7a), rgb(0x50, 0x40, 0x18))    // .cr-h, .end-the, .end-help
    TEXT_COLOR(SKY, rgb(0x8f, 0xd0, 0xff), rgb(0x20, 0x34, 0x50))       // .cr-s
#undef TEXT_COLOR

    // .m-head colors by page
    struct head_colors
    {
        bn::color bar, edge;
    };

    constexpr head_colors HEAD_DEFAULT = { rgb(0xe8, 0x64, 0x3a), rgb(0xa6, 0x3e, 0x1c) };   // BAG
    constexpr head_colors HEAD_TEAM = { rgb(0x4f, 0xa6, 0x4a), rgb(0x2f, 0x6e, 0x2c) };
    constexpr head_colors HEAD_GUIDE = { rgb(0xd0, 0x48, 0x48), rgb(0x8f, 0x2a, 0x25) };
    constexpr head_colors HEAD_CARD = { rgb(0xc7, 0x9a, 0x2e), rgb(0x8a, 0x6a, 0x17) };
    constexpr head_colors HEAD_WATCH = { rgb(0x3a, 0x7c, 0xc8), rgb(0x22, 0x50, 0x8a) };
    constexpr head_colors HEAD_MAP = { rgb(0x4a, 0x9a, 0x8a), rgb(0x2a, 0x66, 0x5a) };
    constexpr head_colors HEAD_OPTIONS = { rgb(0x7a, 0x6a, 0xb8), rgb(0x4e, 0x42, 0x80) };
    constexpr head_colors HEAD_PC = { rgb(0x3a, 0x8a, 0xb0), rgb(0x22, 0x5a, 0x78) };

    // PC_APPS, and MART_ALL: [item, price] (Super Nets after the HUSTLE BADGE)
    constexpr const char* PC_LABELS[3] = { "CRITTER STORAGE", "CRITTER MART", "LOG OFF" };
    constexpr const char* PC_HELP[3] = { "Move critters between your team and the CRITTER BOX.",
                                         "Order Potions, Treats, and Critter Nets online. They come fast!", "Turn off the computer." };
    constexpr int MART_ALL[5][2] = { { mon_data::IT_POTION, 100 }, { mon_data::IT_TREAT, 60 }, { mon_data::IT_SUPER_POTION, 300 },
                                     { mon_data::IT_NET, 150 }, { mon_data::IT_SUPER_NET, 300 } };

    // OPTION_DEFS (the ones a GBA has: no button layout, shell color or screen layout)
    struct option_def
    {
        const char* label;
        int count;
        const char* values[4];
    };

    constexpr option_def OPTION_DEFS[4] = {
        { "Text Speed", 4, { "Slow", "Normal", "Fast", "Instant" } },
        { "Running", 2, { "Hold B", "Always Run" } },
        { "Partner Follows", 2, { "Off", "On" } },
        { "Sound", 3, { "On", "No Music", "Off" } },
    };

    enum page_id { P_MAIN, P_GUIDE, P_ENTRY, P_TEAM, P_SUMMARY, P_BAG, P_CARD, P_WATCH, P_MAP, P_OPTIONS, P_PC, P_STORAGE, P_MART,
                   P_CLOSED };

    struct main_item
    {
        int page;
        const char* label;
        const char* help;
    };

    // MENU_ITEMS (WATCH only once Mom gave it to him)
    constexpr int SAVE_ITEM = -1, EXIT_ITEM = -2;
    constexpr main_item MAIN_ITEMS[] = {
        { P_GUIDE, "FIELD GUIDE", "Every critter you have seen and caught." },
        { P_TEAM, "TEAM", "Check on your partner's health, moves, and stats." },
        { P_BAG, "BAG", "Items you are carrying." },
        { P_WATCH, "WATCH", "Check the time and call Mom, Dad, or Delaney." },
        { P_MAP, "MAP", "See where you are in the neighborhood." },
        { P_CARD, "FLETCHER", "Your trainer card." },
        { SAVE_ITEM, "SAVE", "Save your progress." },
        { P_OPTIONS, "OPTIONS", "Text speed, running, your partner, and sound." },
        { EXIT_ITEM, "EXIT", "Close this menu." },
    };
    constexpr int MAIN_COUNT = int(sizeof(MAIN_ITEMS) / sizeof(MAIN_ITEMS[0]));

    // the bag's pockets (POCKETS)
    constexpr const char* POCKET_LABEL[5] = { "ITEMS", "CANDY", "NETS", "KEY ITEMS", "CLUES" };
    constexpr const char* POCKET_EMPTY[5] = {
        "No healing items. Order some on your computer!", "No candies yet. Look around the neighborhood!",
        "No nets. Dad has some for you!", "No key items.", "No clues yet. Keep your eyes open!"
    };

    bool is_net(int k)
    {
        return k == IT_NET || k == IT_SUPER_NET || k == IT_GOLDEN_NET;
    }

    bool is_clue(int k)
    {
        return k == IT_POPSICLE_STICK || k == IT_BOW_RIBBON || k == IT_WHISTLE_NOTE || k == IT_SANDAL_SKETCH ||
               k == IT_DRAWING_PAGE || k == IT_LAP_CARD || k == IT_STAR_WRAPPER;
    }

    bool is_candy(int k)
    {
        return k == IT_LEVEL_CANDY || k == IT_MEGA_CANDY;
    }

    int pocket_of(int k)
    {
        if(is_candy(k))
        {
            return 1;
        }

        if(is_net(k))
        {
            return 2;
        }

        if(is_clue(k))
        {
            return 4;
        }

        return ITEM_LIST[k].key ? 3 : 0;
    }

    bn::string<8> pad3(int n)
    {
        bn::string<8> s;
        if(n < 100)
        {
            s += '0';
        }
        if(n < 10)
        {
            s += '0';
        }
        s += bn::to_string<4>(n);
        return s;
    }

    bn::string<16> play_time()
    {
        int minutes = int(game.play_frames / 3600);
        bn::string<16> s = bn::to_string<8>(minutes / 60);
        s += ':';
        if(minutes % 60 < 10)
        {
            s += '0';
        }
        s += bn::to_string<4>(minutes % 60);
        return s;
    }

    int guide_counts(bool caught)
    {
        int n = 0, size = guide_size();

        for(int i = 0; i < size; ++i)
        {
            n += caught ? guide_caught(i) : guide_seen(i);
        }

        return n;
    }

    // the menu's background: a 32x32 map over our own tiles (menu_gfx), written cell by cell
    class layer
    {

    public:
        layer() :
            _palette(bn::bg_palette_ptr::create(bn::bg_palette_item(bn::span<const bn::color>(menu_gfx::PALETTE),
                                                                    bn::bpp_mode::BPP_4))),
            _tiles(bn::regular_bg_tiles_ptr::allocate(menu_gfx::TILES, bn::bpp_mode::BPP_4)),
            _map(bn::regular_bg_map_ptr::allocate(bn::size(32, 32), _tiles, _palette)),
            _bg(bn::regular_bg_ptr::create(0, 0, _map))
        {
            const bn::tile* source = reinterpret_cast<const bn::tile*>(menu_tiles_bin);
            bn::tile* vram = _tiles.vram()->data();

            for(int i = 0; i < menu_gfx::TILES; ++i)
            {
                vram[i] = source[i];
            }

            _cells = _map.vram()->data();
            _tiles_offset = _map.tiles_offset();
            _banks_offset = _map.palette_banks_offset();

            for(int i = 0; i < 48; ++i)
            {
                _colors[i] = menu_gfx::PALETTE[i];
            }

            _bg.set_position(8, 48);   // map pixel (0, 0) at the screen's top-left
            _bg.set_priority(1);       // under the dialog box
        }

        void put(int cx, int cy, int tile, int bank = 0)
        {
            if(cx >= 0 && cx < 30 && cy >= 0 && cy < 20)
            {
                _cells[cy * 32 + cx] = bn::regular_bg_map_cell((tile + _tiles_offset) | ((bank + _banks_offset) << 12));
            }
        }

        void fill(int x0, int y0, int x1, int y1, int tile, int bank = 0)
        {
            for(int y = y0; y <= y1; ++y)
            {
                for(int x = x0; x <= x1; ++x)
                {
                    put(x, y, tile, bank);
                }
            }
        }

        // a nine-slice box (first: its top-left tile)
        void box(int first, int x0, int y0, int x1, int y1, int bank = 0)
        {
            for(int y = y0; y <= y1; ++y)
            {
                int row = y == y0 ? 0 : y == y1 ? 2 : 1;

                for(int x = x0; x <= x1; ++x)
                {
                    int col = x == x0 ? 0 : x == x1 ? 2 : 1;
                    put(x, y, first + row * 3 + col, bank);
                }
            }
        }

        // HP or Exp. bar: `tiles` 8 px tiles from (cx, cy), filled `filled` px
        void bar(int cx, int cy, int tiles, int filled, int first, int bank)
        {
            for(int i = 0; i < tiles; ++i)
            {
                int w = bn::max(0, bn::min(8, filled - i * 8));
                put(cx + i, cy, first + w, bank);
            }
        }

        void set_head(const head_colors& c)
        {
            for(int b = 0; b < 3; ++b)
            {
                _colors[b * 16 + menu_gfx::HEAD_COLOR] = c.bar;
                _colors[b * 16 + menu_gfx::HEAD_EDGE_COLOR] = c.edge;
            }

            _palette.set_colors(bn::bg_palette_item(bn::span<const bn::color>(_colors), bn::bpp_mode::BPP_4));
        }

        void set_color(int bank, int index, bn::color c)
        {
            _colors[bank * 16 + index] = c;
            _palette.set_colors(bn::bg_palette_item(bn::span<const bn::color>(_colors), bn::bpp_mode::BPP_4));
        }

        void set_priority(int priority)
        {
            _bg.set_priority(priority);
        }

    private:
        bn::bg_palette_ptr _palette;
        bn::regular_bg_tiles_ptr _tiles;
        bn::regular_bg_map_ptr _map;
        bn::regular_bg_ptr _bg;
        bn::regular_bg_map_cell* _cells;
        int _tiles_offset;
        int _banks_offset;
        bn::color _colors[48];
    };

    class start_menu
    {

    public:
        start_menu(dialog& talk, menu_host& host) :
            _talk(talk),
            _host(host),
            _small(FONT_SMALL),
            _big(FONT_BIG),
            _cursor(bn::sprite_items::choice_cursor.create_sprite(0, 0))
        {
            _small.set_left_alignment();
            _big.set_left_alignment();
            _small.set_bg_priority(1);
            _big.set_bg_priority(1);
            _cursor.set_bg_priority(1);
            _cursor.set_z_order(-10);
        }

        void run();
        void ending(const char* const* titles, const char* const* names, int count);

        // In a battle (battle.cpp choose_team): the TEAM page over the battle to pick a critter. out: the one
        // fighting now; forced: no backing out (one fainted); for_item: any critter will do. -1 if backed out.
        int pick_team(const char* hint, int out, bool forced, int item)
        {
            _prio = 0;   // over the battle's layers and sprites (they're at 1..3)
            _small.set_bg_priority(0);
            _big.set_bg_priority(0);
            _cursor.set_bg_priority(0);
            _away = true;   // nothing to put away: the battle stays where it is, under the page
            _page = P_TEAM;
            _pick_hint = hint;
            _pick_forced = forced;
            _pick_keep = item == PICK_KEEP;
            int n = game.party.size();
            _team = bn::clamp(out, 0, bn::max(n - 1, 0));

            if(forced)
            {
                // openBattleTeam: start on the first one that can still battle
                for(int i = 0; i < n; ++i)
                {
                    if(i != out && game.party[i].hp > 0)
                    {
                        _team = i;
                        break;
                    }
                }
            }
            draw_team();

            auto note = [&](const bn::string_view& s)
            {
                _pick_note = s;
                draw_team();

                for(int f = 0; f < 70; ++f)
                {
                    frame();
                }

                _pick_note.clear();
                draw_team();
            };

            while(true)
            {
                frame();

                if(input::left_pressed() || input::right_pressed())
                {
                    team_move(1, 0);
                    draw_team();
                }
                else if(input::up_pressed() || input::down_pressed())
                {
                    team_move(0, input::down_pressed() ? 1 : -1);
                    draw_team();
                }
                else if((input::b_pressed() || input::start_pressed()) && ! forced)
                {
                    return item == PICK_KEEP ? out : -1;
                }
                else if(input::a_pressed() && n)
                {
                    const critter& m = game.party[_team];

                    if(item >= 0)
                    {
                        // itemTargetPick: not on a fainted critter, nor on one with full HP (no item, no turn)
                        if(m.hp <= 0)
                        {
                            const auto& it = ITEM_LIST[item];
                            bn::string<120> line = critter_name(m);
                            line += " fainted. A ";
                            line += it.name;
                            line += " can't wake it up. Rest at home!";
                            to_upper_item(line, it.name);
                            note(line);
                        }
                        else if(m.hp >= max_hp(m))
                        {
                            note("It won't have any effect.");
                        }
                        else
                        {
                            return _team;
                        }
                    }
                    else if(m.hp <= 0)
                    {
                        bn::string<48> s = critter_name(m);
                        s += " is too tired to battle!";
                        note(s);
                    }
                    else if(_team == out && item == PICK_KEEP)
                    {
                        return out;
                    }
                    else if(_team == out)
                    {
                        bn::string<48> s = critter_name(m);
                        s += " is already out!";
                        note(s);
                    }
                    else
                    {
                        return _team;
                    }
                }
            }
        }

    private:
        dialog& _talk;
        menu_host& _host;
        bn::sprite_text_generator _small;
        bn::sprite_text_generator _big;
        bn::sprite_ptr _cursor;
        bn::optional<layer> _bg;
        bn::vector<bn::sprite_ptr, 100> _text;
        bn::vector<bn::sprite_ptr, 16> _art;
        bn::vector<bn::sprite_ptr, item_points::COUNT> _prizes;   // LENA'S MAP pins on the MAP page
        int _page = P_MAIN;
        bool _away = false;
        bool _ending = false;   // the trainer card at the end of the game
        int _prio = 1;          // bg priority of the page and its sprites (0 over a battle: pick_team)
        const char* _pick_hint = nullptr;   // pick_team: the battle's question, in the help bar
        bool _pick_forced = false;
        bool _pick_keep = false;
        bn::string<120> _pick_note;
        int _blink_from = 0;    // its help line (blinks)

        int _main = 0;
        int _call = 0;          // the WATCH page's contact
        int _opt = 0;           // the OPTIONS page's row
        int _pc = 0;            // the computer: its app, the storage side (0 team, 1 box) and slot, the mart's row and amount
        int _side = 0, _slot = 0, _mart = 0, _qty = 0;

        [[nodiscard]] int mart_count() const
        {
            return trainers::boss_beaten("bobby") ? 5 : 4;   // martList: Super Nets after the HUSTLE BADGE
        }

    public:
        void open_pc()
        {
            _page = P_PC;
        }

    private:
        bn::optional<bn::regular_bg_ptr> _town;   // the MAP page's map (in a window, under the header and over the help)
        int _calling = -1;      // who he called (the menu closes for the call)

        // the main list without the WATCH until he has one (menuItems)
        [[nodiscard]] int item_count() const
        {
            return game.watch ? MAIN_COUNT : MAIN_COUNT - 1;
        }

        [[nodiscard]] const main_item& main_at(int i) const
        {
            return MAIN_ITEMS[! game.watch && i >= 3 ? i + 1 : i];
        }

    public:
        [[nodiscard]] int calling() const
        {
            return _calling;
        }

        // the start menu opens where it was left: main row, team row, bag pocket and row, guide row
        struct places
        {
            int main = 0, team = 0, pocket = 0, bag = 0, bag_top = 0, guide = 0, guide_top = 0;
        };

        void restore(const places& p)
        {
            _main = bn::clamp(p.main, 0, bn::max(item_count() - 1, 0));
            _team = bn::clamp(p.team, 0, bn::max(game.party.size() - 1, 0));
            _pocket = bn::clamp(p.pocket, 0, 4);
            _bag = bn::max(p.bag, 0);
            _bag_top = bn::clamp(p.bag_top, 0, _bag);
            _guide = bn::max(p.guide, 0);
            _guide_top = bn::clamp(p.guide_top, 0, _guide);
        }

        [[nodiscard]] places remember() const
        {
            return places{ _main, _team, _pocket, _bag, _bag_top, _guide, _guide_top };
        }

    private:
        int _team = 0, _pop = -1, _swap = -1, _use = -1, _tab = 0;
        int _pocket = 0, _bag = 0, _bag_top = 0, _bag_pop = -1;
        int _guide = 0, _guide_top = 0;

        // ---------------------------------------------------------------- basics

        void frame()
        {
            ++game.play_frames;

            if(_talk.open())
            {
                _talk.update();
            }

            input::set_busy(_talk.open());
            sound::update();
            bn::core::update();
            input::update();

            if(! _talk.open())
            {
                sound::menu_keys();   // menuInput: every key in the menu has its sound
            }
        }

        void say(const bn::string_view& a, const bn::string_view& b = bn::string_view())
        {
            bn::string_view lines[2] = { a, b };
            _talk.say_views(lines, b.empty() ? 1 : 2);

            while(_talk.open())
            {
                frame();
            }
        }

        bool ask(const bn::string_view& a)
        {
            _talk.say_views(&a, 1, true);

            while(_talk.open())
            {
                frame();
            }

            return _talk.answer();
        }

        void text(int x, int y, const bn::string_view& s, const bn::sprite_palette_item& pal, bool big = false)
        {
            bn::sprite_text_generator& gen = big ? _big : _small;
            gen.set_palette_item(pal);
            gen.generate_top_left(x, y, s, _text);
        }

        void text_right(int right, int y, const bn::string_view& s, const bn::sprite_palette_item& pal, bool big = false)
        {
            text(right - (big ? _big : _small).width(s), y, s, pal, big);
        }

        void text_center(int center, int y, const bn::string_view& s, const bn::sprite_palette_item& pal, bool big = false)
        {
            text(center - (big ? _big : _small).width(s) / 2, y, s, pal, big);
        }

        // word wrap in the small font; returns the y after the last line
        // draw = false: only measure (returns where the next row would go)
        int wrapped(int x, int y, int width, const bn::string_view& s, const bn::sprite_palette_item& pal, int max_lines = 8,
                    int step = 10, bool draw = true)
        {
            bn::string<64> row;
            int lines = 0;
            int i = 0, n = s.size();

            while(i < n && lines < max_lines)
            {
                int j = i;

                while(j < n && s[j] != ' ')
                {
                    ++j;
                }

                bool room = row.size() + 1 + (j - i) <= row.max_size();
                bn::string<64> trial = row;

                if(room)
                {
                    if(! trial.empty())
                    {
                        trial += ' ';
                    }

                    trial.append(s.substr(i, j - i));
                }

                if(! row.empty() && (! room || _small.width(trial) > width))
                {
                    if(draw)
                    {
                        text(x, y, row, pal);
                    }

                    y += step;
                    ++lines;
                    row.clear();
                    continue;
                }

                row = trial;
                i = j + 1;
            }

            if(! row.empty() && lines < max_lines)
            {
                if(draw)
                {
                    text(x, y, row, pal);
                }

                y += step;
            }

            return y;
        }

        void cursor_at(int x, int y)
        {
            _cursor.set_visible(true);
            _cursor.set_position(x + 4 - 120, y + 4 - 80);
        }

        void icon(int species_art, int cx, int cy, bn::fixed scale)
        {
            if(scale == bn::fixed(0.5))
            {
                // the half-size icons (tools/make_icons.py): a quarter of the sprite memory, so a full team fits
                bn::sprite_ptr s = mon_icons::ICON[species_art]->create_sprite(cx - 120, cy - 80);
                s.set_bg_priority(_prio);
                _art.push_back(bn::move(s));
                return;
            }

            bn::sprite_ptr s = mon_art::FRONT[species_art]->create_sprite(cx - 120, cy - 80);
            s.set_bg_priority(1);
            if(scale != 1)
            {
                s.set_scale(scale);
            }
            _art.push_back(bn::move(s));
        }

        void clear()
        {
            _text.clear();
            _art.clear();
            _prizes.clear();
            _cursor.set_visible(false);

            if(_town)
            {
                _town.reset();
                bn::window::outside().restore();
                bn::rect_window::internal().restore();
            }
        }

        // the page frame: stripes, the header bar and the help bar (.menu:not(.page-main))
        void frame_page(const head_colors& head, const bn::string_view& title, const bn::string_view& count = bn::string_view())
        {
            if(! _away)
            {
                _host.put_away();
                _away = true;
                // Butano gives the world's sprite and bg memory back only at the next update: take one now, or a
                // page with lots of text (the trainer card) can run out of sprite VRAM outdoors
                clear();
                bn::core::update();
            }

            if(! _bg)
            {
                _bg.emplace();
                _bg->set_priority(_prio);
            }

            _bg->set_head(head);
            _bg->fill(0, 0, 29, 19, menu_gfx::STRIPE);
            _bg->fill(0, 0, 29, 0, menu_gfx::HEAD);
            _bg->fill(0, 1, 29, 1, menu_gfx::HEAD_BOTTOM);
            _bg->fill(0, 17, 29, 17, menu_gfx::HELP_TOP);
            _bg->fill(0, 18, 29, 19, menu_gfx::HELP);
            text(8, 0, title, WHITE, true);

            if(! count.empty())
            {
                text_right(232, 4, count, WHITE);
            }
        }

        void help(const bn::string_view& s)
        {
            // most fit in 2 lines; a long item description gets 3 tighter ones
            if(wrapped(8, 0, 224, s, WHITE, 3, 9, false) > 18)
            {
                wrapped(8, 136, 224, s, WHITE, 3, 8);
            }
            else
            {
                wrapped(8, 141, 224, s, WHITE, 2, 9);
            }
        }

        // ---------------------------------------------------------------- main list

        void draw_main()
        {
            clear();

            if(_away)
            {
                _bg.reset();
                bn::core::update();   // the page's sprites and bg are given back now, before the world takes its own
                _host.bring_back();
                _away = false;
            }

            // .m-list at the top right, over the world; .m-help across the bottom
            constexpr int X0 = 134, Y0 = 3, W = 104;
            int row = item_count() > 8 ? 12 : item_count() > 7 ? 13 : 14;
            int h = item_count() * row + 12 + (row < 13 ? 12 : 14);   // the clock on top (the web game shows it in a corner)
            int corners[4][2] = { { X0, Y0 }, { X0 + W - 64, Y0 }, { X0, Y0 + h - 64 }, { X0 + W - 64, Y0 + h - 64 } };

            for(int i = 0; i < 4; ++i)
            {
                bn::sprite_ptr s = bn::sprite_items::menu_list.create_sprite(corners[i][0] + 32 - 120, corners[i][1] + 32 - 80, i);
                s.set_bg_priority(1);
                s.set_z_order(10);
                _art.push_back(bn::move(s));
            }

            if(h > 128)
            {
                // the bottom corners again, a bit higher and behind: their middle fills the gap (their edge is covered)
                for(int i = 0; i < 2; ++i)
                {
                    bn::sprite_ptr s = bn::sprite_items::menu_list.create_sprite(corners[2 + i][0] + 32 - 120, Y0 + 32 + 32 - 80, 2 + i);
                    s.set_bg_priority(1);
                    s.set_z_order(11);
                    _art.push_back(bn::move(s));
                }
            }

            for(int i = 0; i < 4; ++i)
            {
                bn::sprite_ptr s = bn::sprite_items::menu_list.create_sprite(i * 64 + 32 - 120, 136 + 32 - 80, 4);
                s.set_bg_priority(1);
                s.set_z_order(10);
                _art.push_back(bn::move(s));
            }

            for(int i = 0; i < item_count(); ++i)
            {
                text(X0 + 20, Y0 + 20 + i * row, main_at(i).label, INK, true);
            }

            bn::string<24> when = "Day ";
            when += bn::to_string<4>(game.day);
            when += "  ";
            time_label(when);
            text(X0 + 12, Y0 + 6, when, MUTED);
            cursor_at(X0 + 10, Y0 + 24 + _main * row);
            wrapped(8, 142, 224, main_at(_main).help, WHITE, 2, 9);
        }

        // ---------------------------------------------------------------- team

        void draw_card(int i)
        {
            int cx0 = i % 2 ? 16 : 1, cy0 = 2 + (i / 2) * 5;
            int x0 = cx0 * 8, y0 = cy0 * 8;

            if(i >= game.party.size())
            {
                _bg->box(menu_gfx::CARD_TL, cx0, cy0, cx0 + 12, cy0 + 4);
                text_center(x0 + 52, y0 + 16, "Empty slot", MUTED);
                return;
            }

            const critter& m = game.party[i];
            int bank = i == _swap ? 2 : i == _team && _pop < 0 ? 1 : i == _team ? 1 : 0;
            _bg->box(menu_gfx::CARD_TL, cx0, cy0, cx0 + 12, cy0 + 4, bank);
            icon(art_of(m), x0 + 15, y0 + 20, bn::fixed(0.5));
            const bn::sprite_palette_item& ink = m.hp <= 0 ? MUTED : INK;
            text(x0 + 28, y0 + 5, critter_name(m), ink);
            bn::string<8> lv = "Lv";
            lv += bn::to_string<4>(m.level);

            if(28 + _small.width(critter_name(m)) + 4 > 100 - _small.width(lv))
            {
                lv = bn::to_string<4>(m.level);   // a long name (Burrowchuck): just the number, so they don't touch
            }

            text_right(x0 + 100, y0 + 5, lv, ink);
            text(x0 + 28, y0 + 16, "HP", MUTED);
            int max = max_hp(m);
            int w = max ? (bn::max(0, int(m.hp)) * 48 + max - 1) / max : 0;
            int pct = max ? m.hp * 100 / max : 0;
            int tone = pct > 50 ? menu_gfx::BAR_GOOD_0 : pct > 20 ? menu_gfx::BAR_WARN_0 : menu_gfx::BAR_BAD_0;
            _bg->bar(cx0 + 5, cy0 + 2, 6, w, tone, bank);
            bn::string<16> hp = bn::to_string<6>(bn::max(0, int(m.hp)));
            hp += '/';
            hp += bn::to_string<6>(max);
            text_right(x0 + 100, y0 + 26, hp, ink);
        }

        void draw_team()
        {
            clear();
            bn::string<8> count = bn::to_string<4>(game.party.size());
            count += "/6";
            frame_page(HEAD_TEAM, _use >= 0 ? "USE ON" : "TEAM", count);

            if(game.party.empty())
            {
                text_center(120, 60, "No partner yet.", INK);
                text_center(120, 72, "Pepper, Flint, and Cinder are waiting downstairs!", INK);
                help("A: choose  B: back");
                return;
            }

            for(int i = 0; i < 6; ++i)
            {
                if(_pop >= 0 && (i == 3 || i == 5))
                {
                    // under the popup: just the card, so its words don't show through
                    int cy0 = 2 + (i / 2) * 5;
                    _bg->box(menu_gfx::CARD_TL, 16, cy0, 28, cy0 + 4);
                    continue;
                }

                draw_card(i);
            }

            if(_pop >= 0)
            {
                // .team-pop: SUMMARY / SWAP / CANCEL
                constexpr const char* ACTIONS[3] = { "SUMMARY", "SWAP", "CANCEL" };
                _bg->box(menu_gfx::POP_TL, 19, 10, 28, 15);

                for(int k = 0; k < 3; ++k)
                {
                    text(19 * 8 + 18, 10 * 8 + 6 + k * 13, ACTIONS[k], INK, true);
                }

                cursor_at(19 * 8 + 8, 10 * 8 + 10 + _pop * 13);
                help("Up/Down: choose  A: OK  B: cancel");
                return;
            }

            int cx0 = _team % 2 ? 16 : 1, cy0 = 2 + (_team / 2) * 5;
            _cursor.set_visible(false);
            (void) cx0;
            (void) cy0;

            if(! _pick_note.empty())
            {
                help(_pick_note);
            }
            else if(_pick_hint)
            {
                bn::string<80> h = _pick_hint;
                h += _pick_forced ? "  A: choose" : _pick_keep ? "  A: choose  B: keep" : "  A: choose  B: back";
                help(h);
            }
            else if(_use >= 0)
            {
                bn::string<64> h = "Use the ";
                h += ITEM_LIST[_use].name;
                h += " on which critter? A: use  B: back";
                help(h);
            }
            else if(_swap >= 0)
            {
                bn::string<64> h = "Move ";
                h += critter_name(game.party[_swap]);
                h += " where? A: swap here  B: cancel";
                help(h);
            }
            else
            {
                help("A: choose  B: back");
            }
        }

        // gridMove: two columns
        void team_move(int dx, int dy)
        {
            int n = game.party.size();

            if(n == 0)
            {
                return;
            }

            int rows = (n + 1) / 2, r = _team / 2, c = _team % 2;

            if(dx)
            {
                int j = r * 2 + (1 - c);
                _team = j < n ? j : (_team + (dx > 0 ? 1 : n - 1)) % n;
            }
            else
            {
                int j = ((r + dy + rows) % rows) * 2 + c;
                _team = bn::min(j, n - 1);
            }
        }

        // itemTargetPick: a healing item on the critter picked
        void use_on(int i)
        {
            critter& m = game.party[i];
            const item& it = ITEM_LIST[_use];
            const char* name = critter_name(m);

            if(is_candy(_use))
            {
                if(m.level >= 100)
                {
                    say("It won't have any effect.");
                    return;
                }

                // candyFeed: the menu steps aside for the grow stage, then comes back to the bag
                --game.bag[_use];
                _host.save_now();
                clear();
                _bg.reset();
                bn::core::update();
                run_candy(_talk, i, _use == IT_MEGA_CANDY ? 5 : 1, it.name);
                _host.save_now();
                _use = -1;
                _page = P_BAG;
                return;
            }

            if(m.hp <= 0)
            {
                bn::string<120> line = name;
                line += " fainted. A ";
                line += it.name;
                line += " can't wake it up. Rest at home!";
                to_upper_item(line, it.name);
                say(line);
                return;
            }

            if(m.hp >= max_hp(m))
            {
                say("It won't have any effect.");
                return;
            }

            int healed = bn::min(int(it.heal), max_hp(m) - m.hp);
            m.hp = int16_t(m.hp + healed);
            --game.bag[_use];
            _host.save_now();
            bn::string<120> first;

            if(_use == IT_TREAT)
            {
                first = name;
                first += " crunched the CRITTER TREAT. Yum!";
            }
            else
            {
                first = "Fletcher used a ";
                first += it.name;
                first += " on ";
                first += name;
                first += '.';
                to_upper_item(first, it.name);
            }

            bn::string<80> second = name;
            second += "'s HP was restored by ";
            second += bn::to_string<6>(healed);
            second += '.';
            draw_team();
            say(first, second);
            _use = -1;
            _page = P_BAG;
        }

        // the web game writes item names in capitals in these lines (it.name.toUpperCase())
        static void to_upper_item(bn::istring_base& line, const char* name)
        {
            bn::string_view n(name);
            int at = -1;

            for(int i = 0; i + n.size() <= line.size(); ++i)
            {
                if(bn::string_view(line.data() + i, n.size()) == n)
                {
                    at = i;
                    break;
                }
            }

            for(int i = 0; at >= 0 && i < n.size(); ++i)
            {
                char& c = line.data()[at + i];
                if(c >= 'a' && c <= 'z')
                {
                    c = char(c - 'a' + 'A');
                }
            }
        }

        void team_input()
        {
            int n = game.party.size();

            if(_pop >= 0)
            {
                if(input::up_pressed() || input::down_pressed())
                {
                    _pop = (_pop + (input::down_pressed() ? 1 : 2)) % 3;
                    draw_team();
                }
                else if(input::a_pressed())
                {
                    int k = _pop;
                    _pop = -1;

                    if(k == 0)
                    {
                        _tab = 0;
                        _page = P_SUMMARY;
                        return;
                    }

                    if(k == 1)
                    {
                        if(n < 2)
                        {
                            draw_team();
                            say("You need at least two critters to swap!");
                        }
                        else
                        {
                            _swap = _team;
                        }
                    }

                    draw_team();
                }
                else if(input::b_pressed())
                {
                    _pop = -1;
                    draw_team();
                }

                return;
            }

            if(input::b_pressed())
            {
                if(_swap >= 0)
                {
                    _swap = -1;
                    draw_team();
                }
                else if(_use >= 0)
                {
                    _use = -1;
                    _page = P_BAG;
                }
                else
                {
                    _page = P_MAIN;
                }

                return;
            }

            if(! n)
            {
                return;
            }

            if(input::left_pressed() || input::right_pressed())
            {
                team_move(1, 0);
                draw_team();
            }
            else if(input::up_pressed() || input::down_pressed())
            {
                team_move(0, input::down_pressed() ? 1 : -1);
                draw_team();
            }
            else if(input::a_pressed())
            {
                if(_use >= 0)
                {
                    use_on(_team);
                    return;
                }

                if(_swap >= 0)
                {
                    if(_swap != _team)
                    {
                        critter t = game.party[_swap];
                        game.party[_swap] = game.party[_team];
                        game.party[_team] = t;
                        _host.save_now();
                    }

                    _swap = -1;
                }
                else
                {
                    _pop = 0;
                }

                draw_team();
            }
        }

        // ---------------------------------------------------------------- summary

        void kv(int y, const bn::string_view& k, const bn::string_view& v, int at = 124)
        {
            text(84, y, k, MUTED);
            text(at, y, v, INK);
        }

        void draw_summary()
        {
            clear();
            const critter& m = game.party[_team];
            const mon& d = MON_LIST[m.species];
            stats st = stats_at(m.species, m.level, m.phase);
            bn::string<32> title = critter_name(m);
            frame_page(HEAD_TEAM, title);
            bn::string<8> lv = "Lv";
            lv += bn::to_string<4>(m.level);
            text(14 + _big.width(title), 4, lv, WHITE);

            // left: the critter and its HP
            icon(art_of(m), 44, 58, bn::fixed(1.5));
            _bg->box(menu_gfx::CARD_TL, 1, 12, 9, 15);
            text(14, 102, "HP", MUTED);
            int max = st.hp;
            int w = max ? (bn::max(0, int(m.hp)) * 48 + max - 1) / max : 0;
            int pct = max ? m.hp * 100 / max : 0;
            int tone = pct > 50 ? menu_gfx::BAR_GOOD_0 : pct > 20 ? menu_gfx::BAR_WARN_0 : menu_gfx::BAR_BAD_0;
            _bg->bar(3, 13, 6, w, tone, 0);
            bn::string<16> hp = bn::to_string<6>(bn::max(0, int(m.hp)));
            hp += '/';
            hp += bn::to_string<6>(max);
            text_right(68, 113, hp, INK);

            // right: the tabs and the page
            constexpr const char* TABS[3] = { "INFO", "STATS", "MOVES" };

            for(int t = 0; t < 3; ++t)
            {
                int c0 = 10 + t * 6;
                _bg->fill(c0, 3, c0 + 5, 3, t == _tab ? menu_gfx::CREAM : menu_gfx::TAB_OFF);
                text_center(c0 * 8 + 24, 24, TABS[t], t == _tab ? RED : INK);
            }

            _bg->fill(10, 4, 28, 16, menu_gfx::CREAM);
            int y = 36;

            if(_tab == 0)
            {
                kv(y, "No.", pad3(guide_index(m.species, m.phase) + 1));
                y += 10;
                kv(y, "Name", d.name);
                y += 10;

                if(d.phases)
                {
                    bn::string<40> ph = phase_label(m);

                    if(m.phase + 1 < d.phases)
                    {
                        ph += " (";
                        ph += PHASE_LABELS[d.phase_label[m.phase + 1]];
                        ph += " at Lv";
                        ph += bn::to_string<4>(d.phase_level[m.phase + 1]);
                        ph += ')';
                    }

                    kv(y, "Phase", ph);
                    y += 10;
                }

                bn::string<24> types = TYPE_NAMES[d.type1];
                if(d.type2 != 255)
                {
                    types += " / ";
                    types += TYPE_NAMES[d.type2];
                }
                kv(y, "Type", types);
                y += 10;
                kv(y, "Kind", d.kind, _small.width(d.kind) > 106 ? 108 : 124);   // a long kind starts nearer its label
                y += 10;
                kv(y, "Trainer", "Fletcher");
                y += 10;
                kv(y, "ID No.", bn::to_string<8>(game.trainer_id));
                y += 10;
                kv(y, "Ability", ABILITY_LIST[d.ability].name);
                y += 9;
                wrapped(84, y, 144, ABILITY_LIST[d.ability].desc, MUTED, 3, 9);
            }
            else if(_tab == 1)
            {
                bn::string<16> v = bn::to_string<6>(bn::max(0, int(m.hp)));
                v += '/';
                v += bn::to_string<6>(st.hp);
                kv(y, "HP", v, 146);
                kv(y + 10, "Attack", bn::to_string<6>(st.atk), 146);
                kv(y + 20, "Defense", bn::to_string<6>(st.def), 146);
                kv(y + 30, "Speed", bn::to_string<6>(st.spd), 146);
                kv(y + 40, "Exp. Points", bn::to_string<10>(m.xp), 146);
                if(m.level < 100)
                {
                    bn::string<16> to = "To Lv";
                    to += bn::to_string<4>(m.level + 1);
                    kv(y + 50, to, bn::to_string<10>(bn::max(0, int(xp_for(m.level + 1) - m.xp))), 146);
                }
                else
                {
                    kv(y + 50, "Max level", "-", 146);
                }
                int lo = xp_for(m.level), hi = xp_for(m.level + 1);
                int fill = m.level >= 100 ? 64 : hi > lo ? bn::max(0, bn::min(64, int((m.xp - lo) * 64 / (hi - lo)))) : 0;
                _bg->bar(11, 13, 8, fill, menu_gfx::BAR_XP_0, 0);
            }
            else
            {
                for(int k = 0; k < m.move_count; ++k)
                {
                    const move& mv = MOVE_LIST[m.moves[k]];
                    text(86, y, mv.name, INK);
                    bn::string<16> pp = "PP ";
                    pp += bn::to_string<4>(m.pp[k]);
                    pp += '/';
                    pp += bn::to_string<4>(mv.pp);
                    text_right(226, y, pp, MUTED);
                    bn::string<48> sub = TYPE_NAMES[mv.type];
                    sub += ", ";

                    if(mv.power)
                    {
                        sub += "Power ";
                        sub += bn::to_string<4>(mv.power);
                        sub += ", Acc. ";
                        sub += bn::to_string<4>(mv.acc);
                    }
                    else
                    {
                        sub += "Status move";
                    }

                    text(86, y + 9, sub, MUTED);
                    y += 21;
                }

                for(int k = 0; k < d.learn_count; ++k)
                {
                    if(d.learnset[k].level > m.level)
                    {
                        bn::string<48> note = "Learns ";
                        note += MOVE_LIST[d.learnset[k].move].name;
                        note += " at Lv";
                        note += bn::to_string<4>(d.learnset[k].level);
                        text(86, 124, note, MUTED);
                        break;
                    }
                }
            }

            help(_team > 0 ? "Left/Right: page  Up/Down: critter  A: lead  B: back"
                           : "Left/Right: page  Up/Down: critter  B: back");
        }

        void summary_input()
        {
            int n = game.party.size();

            if(input::b_pressed())
            {
                _page = P_TEAM;
            }
            else if(input::a_pressed() && _team > 0)
            {
                critter m = game.party[_team];
                game.party.erase(game.party.begin() + _team);
                game.party.insert(game.party.begin(), m);
                _team = 0;
                _host.save_now();
                draw_summary();
                bn::string<48> line = critter_name(m);
                line += " will lead your team!";
                say(line);
            }
            else if(input::left_pressed() || input::right_pressed())
            {
                _tab = (_tab + (input::right_pressed() ? 1 : 2)) % 3;
                draw_summary();
            }
            else if(input::up_pressed() || input::down_pressed())
            {
                _team = (_team + (input::down_pressed() ? 1 : n - 1)) % n;
                draw_summary();
            }
        }

        // ---------------------------------------------------------------- bag

        bn::vector<int, ITEMS> bag_keys() const
        {
            bn::vector<int, ITEMS> out;

            for(int k = 0; k < ITEMS; ++k)
            {
                if(game.bag[k] > 0 && pocket_of(k) == _pocket)
                {
                    out.push_back(k);
                }
            }

            return out;
        }

        void draw_bag()
        {
            clear();
            bn::string<16> money = "$";
            money += bn::to_string<8>(game.money);
            frame_page(HEAD_DEFAULT, "BAG", money);
            bn::vector<int, ITEMS> keys = bag_keys();

            if(_bag >= keys.size())
            {
                _bag = bn::max(0, keys.size() - 1);
            }

            // the pocket tabs: < ITEMS > and a dot for each pocket
            text_center(120, 17, POCKET_LABEL[_pocket], INK, true);
            text(70, 21, "<", MUTED, true);
            text_right(170, 21, ">", MUTED, true);
            _bg->box(menu_gfx::BOX_TL, 1, 4, 28, 16);
            constexpr int ROWS = 6;

            if(_bag < _bag_top)
            {
                _bag_top = _bag;
            }
            else if(_bag >= _bag_top + ROWS)
            {
                _bag_top = _bag - ROWS + 1;
            }

            if(keys.empty())
            {
                wrapped(24, 72, 196, POCKET_EMPTY[_pocket], MUTED, 2);
            }

            for(int r = 0; r < ROWS && _bag_top + r < keys.size(); ++r)
            {
                int k = keys[_bag_top + r];
                int y = 4 * 8 + 7 + r * 15;
                text(24, y, ITEM_LIST[k].name, INK, true);

                if(ITEM_LIST[k].key)
                {
                    text_right(216, y + 4, "KEY", MUTED);
                }
                else
                {
                    bn::string<8> n = "x";
                    n += bn::to_string<4>(game.bag[k]);
                    text_right(216, y + 4, n, INK);
                }
            }

            if(! keys.empty())
            {
                cursor_at(14, 4 * 8 + 11 + (_bag - _bag_top) * 15);
            }

            if(_bag_pop >= 0 && ! keys.empty())
            {
                int k = keys[_bag];
                _bg->box(menu_gfx::POP_TL, 20, 12, 28, 16);
                text(20 * 8 + 18, 12 * 8 + 7, usable(k) ? "USE" : "CHECK", INK, true);
                text(20 * 8 + 18, 12 * 8 + 21, "CANCEL", INK, true);
                cursor_at(20 * 8 + 8, 12 * 8 + 11 + _bag_pop * 14);
            }

            help(keys.empty() ? bn::string_view(POCKET_EMPTY[_pocket]) : bn::string_view(ITEM_LIST[keys[_bag]].desc));
        }

        static bool usable(int k)
        {
            return ITEM_LIST[k].heal || is_candy(k) || k == IT_ENCORE_CHARM || k == IT_WALKIE || k == IT_BIKE;
        }

        // Ray's ENCORE CHARM (useEncore): heal the whole team, once per zone per day
        void use_encore()
        {
            int zn = _host.zone_here();

            if(game.party.empty())
            {
                say("There's no one to heal yet.");
                return;
            }

            if(game.encore[zn] == game.day)
            {
                say("The ENCORE CHARM is resting.", "It works again tomorrow, or in another part of the neighborhood!");
                return;
            }

            game.encore[zn] = int16_t(game.day);

            for(critter& m : game.party)
            {
                heal_critter(m);
            }

            _host.save_now();
            sound::play(sound::fx::SFX_HEAL);
            say("Fletcher held up the ENCORE CHARM. Strum!", "A happy little tune plays... Your whole team is healed!");
        }

        void use_item(int k)
        {
            const item& it = ITEM_LIST[k];

            if(k == IT_ENCORE_CHARM)
            {
                use_encore();
                return;
            }

            if(k == IT_WALKIE || k == IT_BIKE)
            {
                if(k == IT_BIKE && _host.indoors())
                {
                    say("Mom's number one rule: no riding bikes in the house!");
                    return;
                }

                _calling = k == IT_BIKE ? MENU_BIKE : MENU_WALKIE;   // the menu closes first
                _page = P_CLOSED;
                return;
            }

            if(! it.heal && ! is_candy(k))
            {
                bn::string<64> line = "You can't use the ";
                line += it.name;
                line += " right now.";
                say(line);
                return;
            }

            if(game.party.empty())
            {
                say("There's no one to use it on yet.");
                return;
            }

            _use = k;
            _pop = -1;
            _swap = -1;
            _team = 0;

            for(int i = 0; i < game.party.size(); ++i)
            {
                if(game.party[i].hp > 0 && game.party[i].hp < max_hp(game.party[i]))
                {
                    _team = i;
                    break;
                }
            }

            _page = P_TEAM;
        }

        void bag_input()
        {
            bn::vector<int, ITEMS> keys = bag_keys();
            int n = keys.size();

            if(_bag_pop >= 0)
            {
                if(input::up_pressed() || input::down_pressed())
                {
                    _bag_pop = 1 - _bag_pop;
                    draw_bag();
                }
                else if(input::b_pressed())
                {
                    _bag_pop = -1;
                    draw_bag();
                }
                else if(input::a_pressed())
                {
                    int choice = _bag_pop;
                    _bag_pop = -1;
                    draw_bag();

                    if(choice == 0)
                    {
                        int k = keys[_bag];

                        if(usable(k))
                        {
                            use_item(k);
                        }
                        else
                        {
                            say(ITEM_LIST[k].desc);
                        }
                    }
                }

                return;
            }

            if(input::b_pressed())
            {
                _page = P_MAIN;
            }
            else if(input::left_pressed() || input::right_pressed())
            {
                _pocket = (_pocket + (input::right_pressed() ? 1 : 4)) % 5;
                _bag = 0;
                _bag_top = 0;
                draw_bag();
            }
            else if(n && (input::up_pressed() || input::down_pressed()))
            {
                _bag = (_bag + (input::down_pressed() ? 1 : n - 1)) % n;
                draw_bag();
            }
            else if(n && input::a_pressed())
            {
                _bag_pop = 0;
                draw_bag();
            }
        }

        // ---------------------------------------------------------------- field guide

        void draw_guide()
        {
            clear();
            bn::string<32> count = "Seen ";
            count += bn::to_string<4>(guide_counts(false));
            count += "  Caught ";
            count += bn::to_string<4>(guide_counts(true));
            frame_page(HEAD_GUIDE, "FIELD GUIDE", count);
            _bg->box(menu_gfx::BOX_TL, 1, 2, 28, 16);
            int size = guide_size();
            constexpr int ROWS = 9;

            if(_guide < _guide_top)
            {
                _guide_top = _guide;
            }
            else if(_guide >= _guide_top + ROWS)
            {
                _guide_top = _guide - ROWS + 1;
            }

            for(int r = 0; r < ROWS && _guide_top + r < size; ++r)
            {
                int e = _guide_top + r;
                int y = 2 * 8 + 7 + r * 12;
                int sp, ph;
                bool known = guide_entry(e, sp, ph) && guide_seen(e);
                text(24, y + 1, pad3(e + 1), MUTED);
                text(48, y + 1, known ? MON_LIST[sp].name : "?????", known ? INK : MUTED);

                if(known && MON_LIST[sp].phases)
                {
                    text(52 + _small.width(MON_LIST[sp].name), y + 1, PHASE_LABELS[MON_LIST[sp].phase_label[ph]], MUTED);
                }

                if(guide_caught(e))
                {
                    text_right(216, y + 1, "caught", RED);   // the web game's red dot
                }
            }

            cursor_at(14, 2 * 8 + 8 + (_guide - _guide_top) * 12);
            help("Up/Down: move  Left/Right: skip 5  A: look  B: back");
        }

        void guide_input()
        {
            int n = guide_size();

            if(input::b_pressed())
            {
                _page = P_MAIN;
            }
            else if(input::up_pressed() || input::down_pressed())
            {
                _guide = (_guide + (input::down_pressed() ? 1 : n - 1)) % n;
                draw_guide();
            }
            else if(input::left_pressed() || input::right_pressed())
            {
                _guide = bn::max(0, bn::min(n - 1, _guide + (input::right_pressed() ? 5 : -5)));
                draw_guide();
            }
            else if(input::a_pressed())
            {
                if(guide_seen(_guide))
                {
                    _page = P_ENTRY;
                }
                else
                {
                    say("No data yet. Keep exploring to find this critter!");
                }
            }
        }

        void draw_entry()
        {
            clear();
            int sp = 0, ph = 0;
            guide_entry(_guide, sp, ph);
            const mon& d = MON_LIST[sp];
            bn::string<48> title = pad3(_guide + 1);
            title += ' ';
            title += d.name;

            if(d.phases)
            {
                title += " - ";
                title += PHASE_LABELS[d.phase_label[ph]];
            }

            frame_page(HEAD_GUIDE, title);
            _bg->box(menu_gfx::BOX_TL, 1, 2, 28, 16);
            icon(d.art[ph], 48, 66, bn::fixed(1.5));
            bn::string<48> kind = d.kind;
            text(92, 26, kind, INK);
            bn::string<24> types = TYPE_NAMES[d.type1];
            if(d.type2 != 255)
            {
                types += " / ";
                types += TYPE_NAMES[d.type2];
            }
            text(92, 36, types, MUTED);
            // a long blurb (6 lines) packs its rows a little closer, so the growth and caught lines still fit
            int blurb_step = wrapped(92, 0, 128, d.blurb, INK, 6, 10, false) > 50 ? 9 : 10;
            int y = wrapped(92, 50, 128, d.blurb, INK, 6, blurb_step);

            if(d.phases)
            {
                bn::string<64> growth;

                if(ph + 1 < d.phases)
                {
                    const char* next = PHASE_LABELS[d.phase_label[ph + 1]];
                    growth = "Grows into ";
                    growth += next[0] == 'A' ? "an " : "a ";
                    growth += next;
                    growth += " at Lv";
                    growth += bn::to_string<4>(d.phase_level[ph + 1]);
                    growth += '.';
                }
                else
                {
                    growth = "Fully grown.";
                }

                y = wrapped(92, y + 2, 128, growth, MUTED, 2, blurb_step);
            }

            bool on_team = false;

            for(const critter& m : game.party)
            {
                on_team |= m.species == sp;
            }

            text(92, bn::min(y + 2, 126), guide_caught(_guide) ? (on_team ? "On your team" : "Caught") : "Seen", MUTED);
            help("B: back");
        }

        // ---------------------------------------------------------------- the town map

        void draw_map()
        {
            clear();
            frame_page(HEAD_MAP, "MAP");
            constexpr int MX = 6, TOP = 18, BOTTOM = 134, MAP_H = 178;   // the map: one pixel for every 2x2 tiles
            int x, y, hx, hy;
            bn::string<64> label;
            _host.where(x, y, label);
            _host.home(hx, hy);
            int scroll = bn::clamp(y / 2 - (BOTTOM - TOP) / 2, 0, MAP_H - (BOTTOM - TOP));
            // its cells copied over, the parts that aren't open yet under the fog (palette bank 1: fogMap)
            const bn::regular_bg_item& item = bn::regular_bg_items::town_map;
            bn::regular_bg_map_ptr map = bn::regular_bg_map_ptr::allocate(bn::size(32, 32), item.tiles_item().create_tiles(),
                                                                          item.palette_item().create_palette());
            bn::span<bn::regular_bg_map_cell> cells = *map.vram();
            int tiles_offset = map.tiles_offset(), banks_offset = map.palette_banks_offset();

            for(int cy = 0; cy < 32; ++cy)
            {
                for(int cx = 0; cx < 32; ++cx)
                {
                    bn::regular_bg_map_cell_info info(item.map_item().cell(cx, cy));
                    int z = zone_at(cx * 16 + 8, cy * 16 + 8);
                    bool shut = z > 0 && z > game.zone && ! game.game_done;
                    info.set_tile_index(info.tile_index() + tiles_offset);
                    info.set_palette_id(banks_offset + (shut ? 1 : 0));
                    cells[cy * 32 + cx] = info.cell();
                }
            }

            _town = bn::regular_bg_ptr::create(MX + 128 - 120, TOP - scroll + 128 - 80, bn::move(map));
            _town->set_priority(0);
            bn::rect_window inside = bn::rect_window::internal();
            inside.set_boundaries(TOP - 80, MX - 120, BOTTOM - 80, MX + 142 - 120);
            bn::window::outside().set_show_bg(*_town, false);

            // the pins: home, then you on top
            auto pin = [&](int tx, int ty, int frame)
            {
                int px = MX + tx / 2, py = TOP + ty / 2 - scroll;

                if(py >= TOP && py < BOTTOM)
                {
                    bn::sprite_ptr s = bn::sprite_items::map_pins.create_sprite(px - 120, py - 80, frame);
                    s.set_bg_priority(0);
                    s.set_z_order(frame);
                    _art.push_back(bn::move(s));
                }
            };
            // lenaPrizes: a pink mark on every prize nobody has found yet, hidden ones too, in the open zones
            if(game.bag[mon_data::IT_LENA_MAP])
            {
                for(int i = 0; i < item_points::COUNT; ++i)
                {
                    const item_points::point& p = item_points::POINTS[i];
                    int z = zone_at(p.x, p.y);
                    int px = MX + p.x / 2, py = TOP + p.y / 2 - scroll;

                    if((game.found & (uint64_t(1) << i)) || (z > 0 && z > game.zone && ! game.game_done) || py < TOP || py >= BOTTOM)
                    {
                        continue;
                    }

                    if(bn::optional<bn::sprite_ptr> s = bn::sprite_items::map_pins.create_sprite_optional(px - 120, py - 80, 2))
                    {
                        s->set_bg_priority(0);
                        s->set_z_order(2);
                        _prizes.push_back(bn::move(*s));
                    }
                }
            }

            pin(hx, hy, 1);
            pin(x, y, 0);

            // .map-side: where he is, and the legend
            _bg->box(menu_gfx::BOX_TL, 19, 2, 29, 16);
            text(160, 22, "You are at", MUTED);
            int ly = wrapped(160, 34, 72, label, INK, 3, 10);
            constexpr const char* KEYS[3] = { "You", "Home", "Prize" };
            int keys = game.bag[mon_data::IT_LENA_MAP] ? 3 : 2;
            int ky = bn::max(ly + 8, keys == 3 ? 66 : 78);

            for(int i = 0; i < keys; ++i)
            {
                bn::sprite_ptr s = bn::sprite_items::map_pins.create_sprite(164 - 120, ky + 4 + i * 12 - 80, i);
                s.set_bg_priority(1);
                _art.push_back(bn::move(s));
                text(174, ky + i * 12, KEYS[i], INK);
            }

            if(game.zone < 8 && ! game.game_done)
            {
                text(160, ky + keys * 12 + 4, "Pale parts:", MUTED);
                text(160, ky + keys * 12 + 14, "not open yet", MUTED);
            }
            else
            {
                text(160, bn::max(110, ky + keys * 12 + 4), "Thistlewood,", MUTED);
                text(160, bn::max(120, ky + keys * 12 + 14), "Bayshire", MUTED);
            }
            help("B: back");
        }

        // ---------------------------------------------------------------- Fletcher's computer

        void draw_pc()
        {
            clear();
            frame_page(HEAD_PC, "FLETCHER'S COMPUTER");
            _bg->box(menu_gfx::BOX_TL, 1, 2, 28, 12);

            for(int i = 0; i < 3; ++i)
            {
                text(28, 28 + i * 22, PC_LABELS[i], INK, true);
            }

            cursor_at(18, 32 + _pc * 22);
            help(PC_HELP[_pc]);
        }

        void pc_input()
        {
            if(input::up_pressed() || input::down_pressed())
            {
                _pc = (_pc + (input::down_pressed() ? 1 : 2)) % 3;
                draw_pc();
            }
            else if(input::a_pressed())
            {
                if(_pc == 2)
                {
                    _page = P_CLOSED;
                    say("Fletcher turned off the computer.");
                }
                else if(_pc == 0)
                {
                    _side = game.party.empty() ? 1 : 0;
                    _slot = 0;
                    _page = P_STORAGE;
                }
                else
                {
                    _qty = 0;
                    _page = P_MART;
                }
            }
            else if(input::b_pressed())
            {
                _page = P_CLOSED;
                say("Fletcher turned off the computer.");
            }
        }

        [[nodiscard]] int side_count(int side) const
        {
            return side ? game.box.size() : game.party.size();
        }

        [[nodiscard]] const critter& side_at(int side, int i) const
        {
            return side ? game.box[i] : game.party[i];
        }

        void draw_storage()
        {
            clear();
            bn::string<24> count = bn::to_string<4>(game.box.size());
            count += " in the box";
            frame_page(HEAD_PC, "CRITTER STORAGE", count);
            constexpr int ROWS = 9;

            for(int side = 0; side < 2; ++side)
            {
                int c0 = side ? 15 : 1;
                _bg->box(menu_gfx::BOX_TL, c0, 2, c0 + 13, 16);
                int x = c0 * 8 + 8;
                bn::string<24> title = side ? "CRITTER BOX" : "YOUR TEAM ";

                if(! side)
                {
                    title += bn::to_string<4>(game.party.size());
                    title += "/6";
                }

                text(x, 20, title, _side == side ? INK : MUTED);
                int n = side_count(side);
                int first = _side == side ? bn::clamp(_slot - ROWS / 2, 0, bn::max(0, n - ROWS)) : 0;

                if(! n)
                {
                    text(x + 6, 34, side ? "No critters stored yet." : "Empty", MUTED);
                }

                for(int i = first; i < n && i < first + ROWS; ++i)
                {
                    const critter& m = side_at(side, i);
                    int y = 34 + (i - first) * 11;
                    text(x + 6, y, critter_name(m), m.hp <= 0 ? MUTED : INK);
                    bn::string<8> lv = "Lv";
                    lv += bn::to_string<4>(m.level);
                    text_right(x + 100, y, lv, MUTED);

                    if(_side == side && _slot == i)
                    {
                        cursor_at(x - 4, y + 4);
                    }
                }
            }

            if(side_count(_side))
            {
                const critter& m = side_at(_side, _slot);
                bn::string<96> h = critter_name(m);
                h += "  HP ";
                h += bn::to_string<4>(m.hp);
                h += "/";
                h += bn::to_string<4>(max_hp(m));
                h += _side ? "  A: bring to your team" : "  A: send to the CRITTER BOX";
                help(h);
            }
            else
            {
                help("Left/Right: your team or the CRITTER BOX");
            }
        }

        // pcMove
        void storage_move()
        {
            if(! side_count(_side))
            {
                return;
            }

            critter m = side_at(_side, _slot);
            bn::string<80> line = critter_name(m);

            if(_side == 0)
            {
                bool other = false;

                for(int i = 0; i < game.party.size(); ++i)
                {
                    other |= i != _slot && game.party[i].hp > 0;
                }

                if(game.party.size() <= 1)
                {
                    say("You can't send away your last critter!");
                    return;
                }

                if(! other)
                {
                    say("Keep at least one critter that can battle on your team!");
                    return;
                }

                if(game.box.full())
                {
                    say("The CRITTER BOX is full!");
                    return;
                }

                game.party.erase(game.party.begin() + _slot);
                heal_critter(m);
                game.box.push_back(m);
                line += " went into the CRITTER BOX. It's comfy in there!";
            }
            else
            {
                if(game.party.size() >= 6)
                {
                    say("Your team is full! Put a critter in the CRITTER BOX first.");
                    return;
                }

                game.box.erase(game.box.begin() + _slot);
                heal_critter(m);
                game.party.push_back(m);
                line += " joined your team!";
            }

            _slot = bn::max(0, bn::min(_slot, side_count(_side) - 1));
            _host.save_now();   // pcMove: menu.scene.save()
            draw_storage();
            say(line);
        }

        void storage_input()
        {
            if(input::left_pressed() || input::right_pressed())
            {
                _side = input::right_pressed() ? 1 : 0;
                _slot = bn::max(0, bn::min(_slot, side_count(_side) - 1));
                draw_storage();
            }
            else if((input::up_pressed() || input::down_pressed()) && side_count(_side))
            {
                int n = side_count(_side);
                _slot = (_slot + (input::down_pressed() ? 1 : n - 1)) % n;
                draw_storage();
            }
            else if(input::a_pressed())
            {
                storage_move();
            }
            else if(input::b_pressed())
            {
                _page = P_PC;
            }
        }

        void draw_mart()
        {
            clear();
            bn::string<16> money = "$";
            money += bn::to_string<8>(game.money);
            frame_page(HEAD_PC, "CRITTER MART", money);
            _bg->box(menu_gfx::BOX_TL, 1, 2, 28, 16);

            for(int i = 0; i < mart_count(); ++i)
            {
                int k = MART_ALL[i][0], y = 24 + i * 18;
                text(28, y, mon_data::ITEM_LIST[k].name, INK, true);
                bn::string<16> have = "Bag x";
                have += bn::to_string<4>(game.bag[k]);
                text(130, y + 4, have, MUTED);
                bn::string<8> price = "$";
                price += bn::to_string<6>(MART_ALL[i][1]);
                text_right(220, y + 4, price, INK);
            }

            cursor_at(18, 28 + _mart * 18);

            if(_qty)
            {
                // the amount: up/down by one, left/right by ten
                _bg->box(menu_gfx::BOX_TL, 18, 11, 28, 15);
                bn::string<8> q = "x";
                q += char('0' + _qty / 10);
                q += char('0' + _qty % 10);
                text(152, 100, q, INK, true);
                bn::string<12> cost = "$";
                cost += bn::to_string<8>(_qty * MART_ALL[_mart][1]);
                text_right(220, 104, cost, INK);
                help("Up/Down: amount  Left/Right: by 10  A: buy  B: cancel");
            }
            else
            {
                help(mon_data::ITEM_LIST[MART_ALL[_mart][0]].desc);
            }
        }

        void mart_input()
        {
            int price = MART_ALL[_mart][1];

            if(_qty)
            {
                int most = bn::max(1, bn::min(99, game.money / price));
                int d = input::up_pressed() ? 1 : input::down_pressed() ? -1 : input::right_pressed() ? 10 : input::left_pressed() ? -10 : 0;

                if(d)
                {
                    _qty = bn::clamp(_qty + d, 1, most);
                    draw_mart();
                }
                else if(input::a_pressed())
                {
                    // martBuy
                    int k = MART_ALL[_mart][0], q = _qty;
                    _qty = 0;
                    game.money -= price * q;
                    game.bag[k] += q;
                    _host.save_now();
                    draw_mart();
                    bn::string<20> name = mon_data::ITEM_LIST[k].name;

                    for(char& c : name)
                    {
                        c = c >= 'a' && c <= 'z' ? char(c - 32) : c;
                    }

                    if(q > 1)
                    {
                        name += 'S';
                    }

                    bn::string<80> a = "You ordered ";
                    a += bn::to_string<4>(q);
                    a += ' ';
                    a += name;
                    a += " for $";
                    a += bn::to_string<8>(price * q);
                    a += '.';
                    say(a, "Ding-dong! The box is already on the porch. Mom brought it up.");
                    bn::string<48> got = "Fletcher got ";
                    got += bn::to_string<4>(q);
                    got += ' ';
                    got += name;
                    got += '!';
                    say(got);
                }
                else if(input::b_pressed())
                {
                    _qty = 0;
                    draw_mart();
                }

                return;
            }

            if(input::up_pressed() || input::down_pressed())
            {
                _mart = (_mart + (input::down_pressed() ? 1 : mart_count() - 1)) % mart_count();
                draw_mart();
            }
            else if(input::a_pressed())
            {
                // martPick
                if(game.money < price)
                {
                    bn::string<20> name = mon_data::ITEM_LIST[MART_ALL[_mart][0]].name;

                    for(char& c : name)
                    {
                        c = c >= 'a' && c <= 'z' ? char(c - 32) : c;
                    }

                    bn::string<80> a = "A ";
                    a += name;
                    a += " costs $";
                    a += bn::to_string<6>(price);
                    a += ". You only have $";
                    a += bn::to_string<8>(game.money);
                    a += '.';
                    say(a, "Win some battles to earn more money!");
                }
                else
                {
                    _qty = 1;
                    draw_mart();
                }
            }
            else if(input::b_pressed())
            {
                _page = P_PC;
            }
        }

        // ---------------------------------------------------------------- options

        int& option_value(int i)
        {
            save::options& o = save::opts();
            return i == 0 ? o.text : i == 1 ? o.run : i == 2 ? o.follow : o.sound;
        }

        void draw_options()
        {
            clear();
            frame_page(HEAD_OPTIONS, "OPTIONS");
            _bg->box(menu_gfx::BOX_TL, 1, 2, 28, 16);

            for(int i = 0; i < 4; ++i)
            {
                int y = 26 + i * 24;
                text(24, y, OPTION_DEFS[i].label, INK, true);
                bn::string<24> v = "< ";
                v += OPTION_DEFS[i].values[option_value(i)];
                v += " >";
                text_right(220, y + 4, v, i == _opt ? INK : MUTED);
            }

            cursor_at(14, 30 + _opt * 24);
            help("Left/Right: change  B: save and go back");
        }

        void options_input()
        {
            if(input::up_pressed() || input::down_pressed())
            {
                _opt = (_opt + (input::down_pressed() ? 1 : 3)) % 4;
                sound::play(sound::fx::SFX_MOVE);
                draw_options();
            }
            else if(input::left_pressed() || input::right_pressed() || input::a_pressed())
            {
                int n = OPTION_DEFS[_opt].count;
                int& v = option_value(_opt);
                v = (v + (input::left_pressed() ? n - 1 : 1)) % n;
                save::write_options();   // saveOptions
                sound::play(sound::fx::SFX_SELECT);
                draw_options();
            }
            else if(input::b_pressed())
            {
                _page = P_MAIN;
            }
        }

        // ---------------------------------------------------------------- the smartwatch

        void draw_watch()
        {
            clear();
            frame_page(HEAD_WATCH, "SMARTWATCH");
            // the watch face (.w-face): the time, the day, the part of the day
            _bg->box(menu_gfx::BOX_TL, 1, 2, 11, 10);
            bn::string<24> when;
            time_label(when);
            text(18, 30, when, INK, true);
            bn::string<16> day = "Day ";
            day += bn::to_string<4>(game.day);
            text(18, 46, day, MUTED);
            int c = game.clock;
            const char* part = c < 5 * 60 || c >= 20 * 60 ? "Night. Time to be home!" : c < 7 * 60 ? "Sunrise" : c < 12 * 60 ? "Morning"
                : c < 17 * 60 ? "Afternoon" : c < 18 * 60 + 30 ? "Evening" : "Getting dark";
            wrapped(18, 58, 72, part, MUTED, 2, 9);

            // the contacts (CONTACTS, contactStatus)
            _bg->box(menu_gfx::BOX_TL, 12, 2, 28, 16);
            constexpr const char* NAMES[3] = { "Mom", "Dad", "Delaney" };

            for(int i = 0; i < 3; ++i)
            {
                int y = 24 + i * 30;
                text(116, y, NAMES[i], INK, true);
                bn::string<48> status;

                if(i == 0)
                {
                    status = "At home";
                }
                else if(i == 1)
                {
                    status = "At home in his workshop";
                }
                else if(game.rival >= 0 && (game.del_waiting || game.game_done))
                {
                    status = game.game_done ? "Playing in the front yard" : "Waiting in front of the house";
                }
                else if(game.rival >= 0)
                {
                    status = "Out exploring with ";
                    status += MON_LIST[game.rival].name;
                }
                else
                {
                    status = "Probably bugging someone";
                }

                wrapped(116, y + 14, 110, status, MUTED, 2, 9);
            }

            cursor_at(106, 28 + _call * 30);
            help("A: call  B: back");
        }

        void watch_input()
        {
            if(input::up_pressed() || input::down_pressed())
            {
                _call = (_call + (input::down_pressed() ? 1 : 2)) % 3;
                draw_watch();
            }
            else if(input::a_pressed())
            {
                _calling = _call;   // (placeCall: the menu closes, then the call)
                _page = P_CLOSED;
            }
            else if(input::b_pressed())
            {
                _page = P_MAIN;
            }
        }

        // ---------------------------------------------------------------- trainer card

        void draw_card_page()
        {
            clear();
            // (the ID No. goes up in the header, so the whole goal fits)
            bn::string<24> id = "ID No. ";
            id += bn::to_string<8>(game.trainer_id);
            frame_page(HEAD_CARD, "TRAINER CARD", id);
            _bg->box(menu_gfx::BOX_TL, 1, 2, 28, 16);
            text(16, 18, "FLETCHER", INK, true);
            int y = 34;
            auto row = [&](const bn::string_view& k, const bn::string_view& v)
            {
                text(16, y, k, MUTED);
                text(84, y, v, INK);
                y += 9;
            };
            bn::string<16> money = "$";
            money += bn::to_string<8>(game.money);
            row("Money", money);
            bn::string<32> guide = bn::to_string<4>(guide_counts(true));
            guide += " caught, ";
            guide += bn::to_string<4>(guide_counts(false));
            guide += " seen";
            row("Field Guide", guide);
            row("Play time", play_time());
            bn::string<32> partner = "None yet";

            if(! game.party.empty())
            {
                partner = critter_name(game.party[0]);
                partner += " Lv";
                partner += bn::to_string<4>(game.party[0].level);
            }

            row("Partner", partner);

            if(game.rival >= 0)
            {
                bn::string<32> rival = "Delaney - ";
                rival += MON_LIST[game.rival].name;
                row("Rival", rival);
            }

            row("Location", _host.indoors() ? "Home" : "The neighborhood");

            // Fletcher, facing you, at the right
            bn::sprite_ptr me = bn::sprite_items::fletcher.create_sprite(196 - 120, 60 - 80, 0);
            me.set_scale(2);
            me.set_bg_priority(1);
            _art.push_back(bn::move(me));

            // the goal (menu.js goal())
            const char* goal;

            if(! game.dad_intro)
            {
                goal = "Go downstairs and talk to Dad.";
            }
            else if(game.party.empty())
            {
                goal = "Pick a partner: Pepper, Flint, or Cinder.";
            }
            else if(! game.watch)
            {
                goal = "Talk to Mom in the kitchen before heading out.";
            }
            else
            {
                goal = zone_goal();
            }

            bn::string<300> g = "Goal: ";
            g += goal;
            wrapped(16, y + 1, 212, g, INK, 6, 8);   // up to 6 tighter lines: the longest goals (Zone 7, 8) fit
            bn::string<32> badges = "Neighborhood badges ";
            badges += bn::to_string<4>(badge_count());
            badges += "/8";
            _blink_from = _text.size();
            help(_ending ? bn::string_view("All 8 badges! Press A") : bn::string_view(badges));
        }

        // ---------------------------------------------------------------- the loop

        void draw()
        {
            switch(_page)
            {
            case P_MAIN:
                draw_main();
                break;
            case P_TEAM:
                draw_team();
                break;
            case P_SUMMARY:
                draw_summary();
                break;
            case P_BAG:
                draw_bag();
                break;
            case P_GUIDE:
                draw_guide();
                break;
            case P_ENTRY:
                draw_entry();
                break;
            case P_WATCH:
                draw_watch();
                break;
            case P_MAP:
                draw_map();
                break;
            case P_OPTIONS:
                draw_options();
                break;
            case P_PC:
                draw_pc();
                break;
            case P_STORAGE:
                draw_storage();
                break;
            case P_MART:
                draw_mart();
                break;
            default:
                draw_card_page();
                break;
            }
        }

        void main_input()
        {
            if(input::up_pressed() || input::down_pressed())
            {
                _main = (_main + (input::down_pressed() ? 1 : item_count() - 1)) % item_count();
                draw_main();
            }
            else if(input::b_pressed())
            {
                _page = P_CLOSED;
            }
            else if(input::a_pressed())
            {
                int target = main_at(_main).page;

                if(target == EXIT_ITEM)
                {
                    _page = P_CLOSED;
                }
                else if(target == SAVE_ITEM)
                {
                    if(ask("Would you like to save the game?"))
                    {
                        _host.save_now();
                        bn::string<48> line = "Fletcher saved the game in SLOT ";
                        line += char('1' + save::current());
                        line += '!';
                        say(line);
                    }
                }
                else
                {
                    if(target == P_TEAM)
                    {
                        _team = bn::min(_team, bn::max(0, game.party.size() - 1));
                        _pop = -1;
                        _swap = -1;
                    }
                    else if(target == P_BAG)
                    {
                        _bag_pop = -1;
                    }

                    _page = target;
                }
            }
        }
    };

    void start_menu::run()
    {
        int shown = -1;

        while(true)
        {
            if(_page == P_CLOSED)
            {
                break;
            }

            if(_page != shown)
            {
                shown = _page;
                draw();
            }

            frame();

            if(_talk.open())
            {
                continue;
            }

            if(input::start_pressed())
            {
                _page = P_CLOSED;   // START closes the menu from any page
                break;
            }

            int before = _page;

            switch(_page)
            {
            case P_MAIN:
                main_input();
                break;
            case P_TEAM:
                team_input();
                break;
            case P_SUMMARY:
                summary_input();
                break;
            case P_BAG:
                bag_input();
                break;
            case P_GUIDE:
                guide_input();
                break;
            case P_ENTRY:
                if(input::b_pressed())
                {
                    _page = P_GUIDE;
                }
                break;
            case P_WATCH:
                watch_input();
                break;
            case P_OPTIONS:
                options_input();
                break;
            case P_PC:
                pc_input();
                break;
            case P_STORAGE:
                storage_input();
                break;
            case P_MART:
                mart_input();
                break;
            default:
                if(input::b_pressed())
                {
                    _page = P_MAIN;
                }
                break;
            }

            if(_page != before)
            {
                shown = -1;
            }
        }

        clear();
        _art.clear();

        if(_away)
        {
            _bg.reset();
            bn::core::update();   // (as in draw_main: free the page before the world comes back)
            _host.bring_back();
            _away = false;
        }
    }
    // ---------------------------------------------------------------- the end (zones.js openEnding, endingPage)

    namespace
    {
        // CREDITS: h (big, yellow), s (light blue), p (white), g (a gap); '*' is the web game's middle dot
        struct credit
        {
            char kind;
            const char* a;
            const char* b;   // a route trainer's name (a: their title)
        };

        constexpr credit CREDIT_TOP[] = {
            { 'h', "ADVENTURES OF FLETCHER", nullptr }, { 'p', "Made by Porchlight Games Studio", nullptr }, { 'g', nullptr, nullptr },
            { 's', "STARRING", nullptr }, { 'p', "Fletcher", nullptr }, { 'p', "Delaney", nullptr }, { 'p', "Mom", nullptr },
            { 'p', "Dad", nullptr }, { 'g', nullptr, nullptr },
            { 's', "THE PETS", nullptr }, { 'p', "Pepper*Flint*Cinder", nullptr }, { 'g', nullptr, nullptr },
            { 's', "THE FRIENDS", nullptr }, { 'p', "Jonas*Nina", nullptr }, { 'p', "Desmond*Rhett", nullptr },
            { 'p', "Bobby*Toby", nullptr }, { 'p', "Elodie*Lena", nullptr }, { 'p', "Remy*Iona", nullptr }, { 'g', nullptr, nullptr },
            { 's', "THE GROWN-UPS", nullptr }, { 'p', "Clark", nullptr }, { 'p', "Miss Greta", nullptr }, { 'p', "Old Conrad", nullptr },
            { 'p', "Mr. Thornton", nullptr }, { 'g', nullptr, nullptr },
            { 's', "THE NEIGHBORS", nullptr },
        };

        constexpr credit CREDIT_END[] = {
            { 'g', nullptr, nullptr },
            { 's', "THE CRITTERS", nullptr }, { 'p', "Every critter in the neighborhood", nullptr }, { 'g', nullptr, nullptr },
            { 'p', "Fawn Dr*Thistlewood, Bayshire", nullptr }, { 'g', nullptr, nullptr }, { 'h', "THE END", nullptr },
        };

        // a line's height and where its text sits in it (.cr-h, .cr-s, .cr-p and .cr-gap at 1cqw = 2.4 px)
        constexpr int credit_height(char kind)
        {
            return kind == 'h' ? 28 : kind == 's' ? 16 : 14;
        }

        constexpr int credit_text_y(char kind)
        {
            return kind == 'h' ? 6 : kind == 's' ? 4 : 2;
        }

        constexpr int ROLL_FRAMES = 46 * 60;      // the roll and the parade (46s)
        constexpr int CREDITS_FRAMES = 48 * 60;   // CREDITS_MS: then THE END by itself
        constexpr int A_DELAY = 24;               // A counts 400 ms after a page opens
        constexpr int VIEW_BOTTOM = 128;          // .cr-view: the parade band below
        constexpr int ART = 36, ART_GAP = 5;      // a critter in the parade (15cqw: 40 px art at 0.9) and the gap (2cqw)
    }

    void start_menu::ending(const char* const* titles, const char* const* names, int count)
    {
        auto tick = [&]()
        {
            input::set_busy(false);
            sound::update();
            bn::core::update();
            input::update();
        };

        // blink 1s steps(2)
        auto blink = [&](int t, int from)
        {
            bool on = (t / 30) % 2 == 0;

            for(int i = from; i < _text.size(); ++i)
            {
                _text[i].set_visible(on);
            }
        };

        // ---- the card, with all 8 badges
        _ending = true;
        _page = P_CARD;
        draw_card_page();

        for(int t = 0; ; ++t)
        {
            blink(t, _blink_from);
            tick();

            if(t >= A_DELAY && input::a_pressed())
            {
                break;
            }
        }

        // ---- the credits, rolling up out from behind the critter parade
        clear();
        _art.clear();
        _bg.reset();
        bn::bg_palettes::set_transparent_color(rgb(0x08, 0x08, 0x0e));
        _bg.emplace();
        _bg->set_priority(0);   // over the names (they come out from behind it), under the critters
        _bg->fill(0, 0, 29, 19, menu_gfx::BLANK);

        // .cr-parade: linear-gradient(#08080e, #14142a), in steps
        constexpr bn::color BAND[3] = { rgb(0x0b, 0x0b, 0x15), rgb(0x0f, 0x0f, 0x1f), rgb(0x12, 0x12, 0x27) };

        for(int b = 0; b < 3; ++b)
        {
            _bg->set_color(b, menu_gfx::HEAD_COLOR, BAND[b]);
        }

        _bg->fill(0, 16, 29, 16, menu_gfx::HEAD, 0);
        _bg->fill(0, 17, 29, 17, menu_gfx::HEAD, 1);
        _bg->fill(0, 18, 29, 19, menu_gfx::HEAD, 2);

        // the lines
        constexpr int TOP_COUNT = sizeof(CREDIT_TOP) / sizeof(CREDIT_TOP[0]);
        constexpr int END_COUNT = sizeof(CREDIT_END) / sizeof(CREDIT_END[0]);
        credit lines[TOP_COUNT + 40 + END_COUNT];
        int n = 0;

        for(const credit& c : CREDIT_TOP)
        {
            lines[n++] = c;
        }

        for(int i = 0; i < count && i < 40; ++i)
        {
            lines[n++] = { 'p', titles[i], names[i] };
        }

        for(const credit& c : CREDIT_END)
        {
            lines[n++] = c;
        }

        int tops[TOP_COUNT + 40 + END_COUNT];
        int total = 0;

        for(int i = 0; i < n; ++i)
        {
            tops[i] = total;
            total += credit_height(lines[i].kind);
        }

        struct shown_line
        {
            int index;
            bn::vector<bn::sprite_ptr, 12> sprites;
        };

        bn::vector<shown_line, 16> shown;
        int next = 0;
        int offset = VIEW_BOTTOM;   // top:100% of the view

        auto show_line = [&](int i)
        {
            const credit& c = lines[i];
            shown.push_back(shown_line{ i, {} });

            if(c.kind == 'g')
            {
                return;
            }

            bn::string<64> s;

            if(c.b)
            {
                // cap2(title) + " " + name
                if(c.a && c.a[0])
                {
                    bool first = true;

                    for(const char* p = c.a; *p; ++p)
                    {
                        char ch = *p;

                        if(! first && ch >= 'A' && ch <= 'Z')
                        {
                            ch = char(ch - 'A' + 'a');
                        }

                        first = ch == ' ';
                        s += ch;
                    }

                    s += ' ';
                }

                s += c.b;
            }
            else
            {
                s = c.a;
            }

            bool big = c.kind == 'h';
            bn::sprite_text_generator& gen = big ? _big : _small;
            gen.set_palette_item(c.kind == 'h' ? YELLOW : c.kind == 's' ? SKY : WHITE);

            // " · " between names: three spaces, with a dot up in the middle
            constexpr int DOT_GAP = 3;
            bn::string<64> plain;
            int dots[4];
            int dot_count = 0;

            for(char ch : s)
            {
                if(ch == '*')
                {
                    if(dot_count < 4)
                    {
                        dots[dot_count++] = gen.width(plain);
                    }

                    for(int k = 0; k < DOT_GAP; ++k)
                    {
                        plain += ' ';
                    }
                }
                else
                {
                    plain += ch;
                }
            }

            int x = 120 - gen.width(plain) / 2;
            int y = offset + tops[i] + credit_text_y(c.kind);
            bn::ivector<bn::sprite_ptr>& out = shown.back().sprites;
            gen.generate_top_left(x, y, plain, out);

            int gap = gen.width("   ");

            for(int k = 0; k < dot_count; ++k)
            {
                gen.generate_top_left(x + dots[k] + gap / 2 - 1, y - 3, ".", out);
            }
        };

        // .cr-parade: every critter but the mythical ones, by number, grown up
        int parade[MONS];
        int parade_count = 0;

        for(int i = 0; i < MONS; ++i)
        {
            if(! MON_LIST[i].mythical)
            {
                int k = parade_count++;

                while(k > 0 && MON_LIST[parade[k - 1]].no > MON_LIST[i].no)
                {
                    parade[k] = parade[k - 1];
                    --k;
                }

                parade[k] = i;
            }
        }

        int parade_width = parade_count * (ART + ART_GAP) - ART_GAP;
        bn::sprite_affine_mat_ptr small_art = bn::sprite_affine_mat_ptr::create();
        small_art.set_scale(bn::fixed(0.9));

        struct marcher
        {
            int index;
            bn::sprite_ptr sprite;
        };

        bn::vector<marcher, 12> marchers;
        int next_marcher = 0;

        for(int t = 0; ; ++t)
        {
            // roll: translateY(-100% - 70cqw) over 46s
            int f = bn::min(t, ROLL_FRAMES);
            int new_offset = VIEW_BOTTOM - (total + 168) * f / ROLL_FRAMES;
            int dy = new_offset - offset;
            offset = new_offset;

            if(dy)
            {
                for(shown_line& l : shown)
                {
                    for(bn::sprite_ptr& sp : l.sprites)
                    {
                        sp.set_y(sp.y() + dy);
                    }
                }
            }

            while(! shown.empty() && offset + tops[shown[0].index] + credit_height(lines[shown[0].index].kind) < -8)
            {
                shown.erase(shown.begin());
            }

            while(next < n && offset + tops[next] < VIEW_BOTTOM + 8 && ! shown.full())
            {
                show_line(next++);
            }

            // parade: translateX(-100% - 110cqw) over 46s, from the right edge
            int left = 240 - (parade_width + 264) * f / ROLL_FRAMES;

            while(! marchers.empty() && left + marchers[0].index * (ART + ART_GAP) + ART < -8)
            {
                marchers.erase(marchers.begin());
            }

            while(next_marcher < parade_count && left + next_marcher * (ART + ART_GAP) < 248 && ! marchers.full())
            {
                const mon& d = MON_LIST[parade[next_marcher]];
                int art = d.art[d.phases ? d.phases - 1 : 0];
                bn::sprite_ptr sp = mon_art::FRONT[art]->create_sprite(0, 0);
                sp.set_affine_mat(small_art);
                sp.set_bg_priority(0);
                marchers.push_back(marcher{ next_marcher, bn::move(sp) });
                ++next_marcher;
            }

            for(marcher& m : marchers)
            {
                int cx = left + m.index * (ART + ART_GAP) + ART / 2;
                m.sprite.set_position(cx - 120, 160 - 1 - ART / 2 - 80);
            }

            tick();

            if(t >= CREDITS_FRAMES || (t >= A_DELAY && input::a_pressed()))
            {
                break;
            }
        }

        shown.clear();
        marchers.clear();

        // ---- THE END
        _bg->fill(0, 0, 29, 19, menu_gfx::BLANK);
        bn::sprite_affine_mat_ptr twice = bn::sprite_affine_mat_ptr::create();
        twice.set_scale(2);
        _big.set_palette_item(YELLOW);
        _big.generate_top_left(120 - _big.width("THE END") / 2, 50, "THE END", _text);

        for(bn::sprite_ptr& sp : _text)
        {
            // .end-the: twice as big, around the middle of the line
            sp.set_affine_mat(twice);
            sp.set_x(sp.x() * 2);
            sp.set_y((sp.y() - (58 - 80)) * 2 + (58 - 80));
        }

        _big.set_palette_item(WHITE);
        _big.generate_top_left(120 - _big.width("Thanks for playing!") / 2, 82, "Thanks for playing!", _text);
        int help_from = _text.size();
        _small.set_palette_item(YELLOW);
        _small.generate_top_left(120 - _small.width("Press A") / 2, 108, "Press A", _text);

        for(int t = 0; ; ++t)
        {
            blink(t, help_from);
            tick();

            if(t >= A_DELAY && input::a_pressed())
            {
                break;
            }
        }

        _text.clear();
        _bg.reset();
        bn::bg_palettes::set_transparent_color(bn::color(0, 0, 0));
        _ending = false;
    }

}

void run_pc(dialog& talk, menu_host& host)
{
    alignas(start_menu) static BN_DATA_EWRAM_BSS uint8_t storage[sizeof(start_menu)];
    start_menu* m = new(storage) start_menu(talk, host);
    m->open_pc();
    m->run();
    m->~start_menu();
}

int run_team_pick(dialog& talk, const char* hint, int out, bool forced, int item)
{
    struct battle_host final : menu_host
    {
        void put_away() override {}
        void bring_back() override {}
        void save_now() override {}
        [[nodiscard]] bool indoors() const override { return false; }
        [[nodiscard]] int zone_here() const override { return 0; }
        void where(int& x, int& y, bn::istring& label) const override { x = 0; y = 0; label = ""; }
        void home(int& x, int& y) const override { x = 0; y = 0; }
    };

    alignas(start_menu) static BN_DATA_EWRAM_BSS uint8_t storage[sizeof(start_menu)];
    battle_host none;
    start_menu* m = new(storage) start_menu(talk, none);
    int pick = m->pick_team(hint, out, forced, item);
    m->~start_menu();
    bn::core::update();   // the page's sprite and bg memory comes back before the battle draws again
    return pick;
}

int run_menu(dialog& talk, menu_host& host)
{
    // in EWRAM: the stack (in IWRAM) is already deep under main()
    alignas(start_menu) static BN_DATA_EWRAM_BSS uint8_t storage[sizeof(start_menu)];
    sound::play(sound::fx::SFX_MENU);   // openMenu
    static start_menu::places left_at;
    start_menu* m = new(storage) start_menu(talk, host);
    m->restore(left_at);
    m->run();
    left_at = m->remember();
    int calling = m->calling();
    m->~start_menu();
    return calling;
}

void run_ending(dialog& talk, menu_host& host, const char* const* titles, const char* const* names, int count)
{
    alignas(start_menu) static BN_DATA_EWRAM_BSS uint8_t storage[sizeof(start_menu)];
    start_menu* m = new(storage) start_menu(talk, host);
    m->ending(titles, names, count);
    m->~start_menu();
}
