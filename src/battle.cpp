#include "battle.h"

#include "menu.h"
#include "faces.h"

#include <new>


#include "bn_core.h"
#include "bn_bg_palette_item.h"
#include "bn_bg_palette_ptr.h"
#include "bn_bg_palettes.h"
#include "bn_blending.h"
#include "bn_color.h"
#include "bn_math.h"
#include "bn_optional.h"
#include "bn_regular_bg_map_cell.h"
#include "bn_regular_bg_map_ptr.h"
#include "bn_regular_bg_ptr.h"
#include "bn_regular_bg_tiles_ptr.h"
#include "bn_size.h"
#include "bn_span.h"
#include "bn_sprite_palette_item.h"
#include "bn_sprite_palettes.h"
#include "bn_sprite_palette_ptr.h"
#include "bn_sprite_ptr.h"
#include "bn_sprite_shape_size.h"
#include "bn_sprite_tiles_item.h"
#include "bn_sprite_tiles_ptr.h"
#include "bn_sprite_text_generator.h"
#include "bn_string.h"
#include "bn_tile.h"
#include "bn_vector.h"

#include "battle_bg_tiles_bin.h"
#include "battle_gfx.h"
#include "battle_ui_tiles_bin.h"
#include "fx_cells_bin.h"
#include "fx_data.h"
#include "fx_frames_bin.h"
#include "fx_tiles_bin.h"
#include "bn_sprite_items_choice_cursor.h"
#include "bn_sprite_items_net.h"
#include "bn_sprite_items_net_open.h"
#include "bn_sprite_items_net_open_super.h"
#include "bn_sprite_items_net_open_gold.h"
#include "bn_sprite_items_catch_star.h"
#include "bn_sprite_items_net_gold.h"
#include "bn_sprite_items_net_super.h"
#include "bn_sprite_items_type_tags.h"
#include "fonts.h"
#include "dialog.h"
#include "input.h"
#include "mon_art.h"
#include "mon_data.h"
#include "story.h"
#include "sound.h"
#include "trainer_data.h"

using namespace mon_data;

namespace
{
    constexpr int ME = 0, FOE = 1;
    constexpr int ATK = 0, DEF = 1, SPD = 2;

    using line = bn::string<112>;
    using text_sprites = bn::vector<bn::sprite_ptr, 40>;

    // battle.js: the web game's milliseconds, at 60 frames a second
    constexpr int frames(int ms)
    {
        return (ms * 60 + 500) / 1000;
    }

    // move animations: each frame is up to this many 16x16 sprites (tools/export_fx.py), shown for 2 frames (30 fps)
    constexpr int FX_POOL = 28;
    static_assert(fx_data::MOVES == mon_data::MOVES, "tools/export_fx.py and tools/export_battle.py out of step");
    BN_DATA_EWRAM_BSS bn::tile fx_buffer[FX_POOL][4];

    // Math.pow(p, 0.25), with Newton's method (no libm here)
    double root2(double x)
    {
        if(x <= 0)
        {
            return 0;
        }

        double r = x > 1 ? x : 1;

        for(int i = 0; i < 40; ++i)
        {
            r = 0.5 * (r + x / r);
        }

        return r;
    }

    double root4(double x)
    {
        return root2(root2(x));
    }

    double rnd()
    {
        return rules_rng().get_int(1 << 30) / double(1 << 30);
    }

    constexpr bn::color INK(0x2a >> 3, 0x2a >> 3, 0x33 >> 3);
    constexpr bn::color CREAM(0xf8 >> 3, 0xf4 >> 3, 0xe8 >> 3);
    constexpr bn::color GRAY(0xa0 >> 3, 0xa4 >> 3, 0xb4 >> 3);
    constexpr bn::color BLUE(0x4a >> 3, 0x5a >> 3, 0x8a >> 3);
    constexpr bn::color RED(0xd0 >> 3, 0x48 >> 3, 0x48 >> 3);
    constexpr bn::color SHADE(0xd8 >> 3, 0xd2 >> 3, 0xc4 >> 3);   // fonts.h: the drop shadow (color 12) on cream
    constexpr bn::color INK_COLORS[16] = {
        CREAM, INK, INK, INK, INK, INK, INK, INK, INK, INK, INK, INK, SHADE, INK, INK, INK
    };
    constexpr bn::color GRAY_COLORS[16] = {
        CREAM, GRAY, GRAY, GRAY, GRAY, GRAY, GRAY, GRAY, GRAY, GRAY, GRAY, GRAY, CREAM, GRAY, GRAY, GRAY
    };
    constexpr bn::color BLUE_COLORS[16] = {
        CREAM, BLUE, BLUE, BLUE, BLUE, BLUE, BLUE, BLUE, BLUE, BLUE, BLUE, BLUE, SHADE, BLUE, BLUE, BLUE
    };
    constexpr bn::color RED_COLORS[16] = {
        CREAM, RED, RED, RED, RED, RED, RED, RED, RED, RED, RED, RED, SHADE, RED, RED, RED
    };
    constexpr bn::sprite_palette_item INK_PALETTE(INK_COLORS, bn::bpp_mode::BPP_4);
    constexpr bn::color HINT(0x9f >> 3, 0xb0 >> 3, 0xd8 >> 3);
    constexpr bn::color STAGE(0x1a >> 3, 0x24 >> 3, 0x48 >> 3);
    constexpr bn::color HINT_COLORS[16] = {
        STAGE, HINT, HINT, HINT, HINT, HINT, HINT, HINT, HINT, HINT, HINT, HINT, STAGE, HINT, HINT, HINT
    };
    constexpr bn::sprite_palette_item HINT_PALETTE(HINT_COLORS, bn::bpp_mode::BPP_4);
    constexpr bn::sprite_palette_item GRAY_PALETTE(GRAY_COLORS, bn::bpp_mode::BPP_4);
    constexpr bn::sprite_palette_item BLUE_PALETTE(BLUE_COLORS, bn::bpp_mode::BPP_4);
    constexpr bn::sprite_palette_item RED_PALETTE(RED_COLORS, bn::bpp_mode::BPP_4);

    // the panel's boxes (tools/export_battle.py PANELS), screen pixels
    struct rect
    {
        int x0, y0, x1, y1;
    };

    constexpr rect ACT_MSG { 5, 116, 123, 155 }, ACT_GRID { 127, 116, 235, 155 };
    constexpr rect MOVE_GRID { 5, 116, 150, 155 }, MOVE_INFO { 154, 116, 235, 155 };
    constexpr rect BAG_LIST { 5, 116, 144, 155 }, BAG_INFO { 148, 116, 235, 155 };
    constexpr rect FULL { 5, 116, 235, 155 };

    constexpr int BAG_CHOICES[] = { IT_POTION, IT_SUPER_POTION, IT_TREAT, IT_NET, IT_SUPER_NET, IT_GOLDEN_NET };

    // net.png drawn 32x32 at right 18%, top 22% (transform-origin 50% 85%)
    constexpr int NET_X = 181, NET_Y = 51;

    // a background layer drawn cell by cell from exported tiles (like room_view)
    class layer
    {

    public:
        layer(bn::span<const bn::color> palette, const uint8_t* tiles_bin, int first_tile, int tile_count, int priority) :
            _palette(bn::bg_palette_ptr::create(bn::bg_palette_item(palette, bn::bpp_mode::BPP_4))),
            _tiles(bn::regular_bg_tiles_ptr::allocate(tile_count, bn::bpp_mode::BPP_4)),
            _map(bn::regular_bg_map_ptr::allocate(bn::size(32, 32), _tiles, _palette)),
            _bg(bn::regular_bg_ptr::create(0, 0, _map))
        {
            const bn::tile* source = reinterpret_cast<const bn::tile*>(tiles_bin) + first_tile;
            bn::tile* vram = _tiles.vram()->data();

            for(int i = 0; i < tile_count; ++i)
            {
                vram[i] = source[i];
            }

            _cells = _map.vram()->data();
            _tiles_offset = _map.tiles_offset();
            _banks_offset = _map.palette_banks_offset();

            for(int i = 0; i < 32 * 32; ++i)
            {
                _cells[i] = blank();
            }

            _bg.set_position(8, 48);   // map pixel (0, 0) at the screen's top-left
            _bg.set_priority(priority);
        }

        // an empty cell: our own tile 0 (blank in the UI set). Tile 0 of the char block may be another background's.
        bn::regular_bg_map_cell blank() const
        {
            return bn::regular_bg_map_cell(_tiles_offset);
        }

        // at: cy * 30 + cx; entry: bits 0-9 tile, 12-15 bank
        void put(int at, unsigned entry)
        {
            int cy = at / 30, cx = at % 30;
            unsigned tile = entry & 0x3FF;
            _cells[cy * 32 + cx] = tile ? bn::regular_bg_map_cell((tile + _tiles_offset) | (((entry >> 12) + _banks_offset) << 12)) : blank();
        }

        void clear_rows(int from, int to)
        {
            for(int cy = from; cy <= to; ++cy)
            {
                for(int cx = 0; cx < 32; ++cx)
                {
                    _cells[cy * 32 + cx] = blank();
                }
            }
        }

        void set_visible(bool visible)
        {
            _bg.set_visible(visible);
        }

        void set_fade(bn::color color, bn::fixed intensity)
        {
            _palette.set_fade(color, intensity);
        }

        // the screen shake moves the whole field
        void set_offset(int dx, int dy)
        {
            _bg.set_position(8 + dx, 48 + dy);
        }

    private:
        bn::bg_palette_ptr _palette;
        bn::regular_bg_tiles_ptr _tiles;
        bn::regular_bg_map_ptr _map;
        bn::regular_bg_ptr _bg;
        bn::regular_bg_map_cell* _cells;
        int _tiles_offset;
        int _banks_offset;
    };

    // one critter on the field: its art, where it stands, and what the animations do to it right now
    struct mon_view
    {
        bn::optional<bn::sprite_ptr> sprite;
        int x = 0, y = 0;            // screen center at rest
        double scale = 1;            // the web's BATTLE_SCALE / FOE_SCALE (drawn at 2x that)
        double dx = 0, dy = 0;       // offset from an animation
        double shrink = 1;           // netted
        bool shown = false;
        bool blink_off = false;
        int tint = 0;                // 0 none, 1 white (hit), 2 glow (stat up), 3 dark (stat down)
        int alpha = 16;              // fading out (faint), 16 = solid
    };

    class fight
    {

    public:
        fight(dialog& talk, const battle_setup& setup) :
            _talk(talk),
            _ui(bn::span<const bn::color>(battle_gfx::UI_PALETTE), battle_ui_tiles_bin, 0, battle_gfx::UI_TILES, 2),
            _text(fonts::FONT_SMALL),
            _big(fonts::FONT_NORMAL),
            _cursor(bn::sprite_items::choice_cursor.create_sprite(0, 0)),
            _tag(bn::sprite_items::type_tags.create_sprite(0, 0)),
            _backdrop(setup.backdrop),
            _foe(setup.foe),
            _trainer(setup.trainer),
            _rematch(setup.rematch)
        {
            if(trainer())
            {
                _music = coach().boss ? audio_info::SONG_BOSS : audio_info::SONG_TRAINER;   // musicForPlace()
            }

            _foe_count = trainer() ? setup.team_count : 1;

            for(int i = 0; i < _foe_count; ++i)
            {
                _foes[i] = trainer() ? setup.team[i] : setup.foe;
            }

            _foe = _foes[0];

            build_back();

            _text.set_left_alignment();
            _text.set_bg_priority(1);
            _text.set_palette_item(INK_PALETTE);
            _big.set_left_alignment();
            _big.set_bg_priority(1);
            _big.set_palette_item(INK_PALETTE);
            _cursor.set_bg_priority(1);
            _cursor.set_visible(false);
            _tag.set_bg_priority(1);
            _tag.set_visible(false);

            for(int i = 0; i < game.party.size(); ++i)
            {
                if(game.party[i].hp > 0)
                {
                    _me = i;
                    break;
                }
            }

            _fought = 1 << _me;
            const int* pad = battle_gfx::PADS[_backdrop];
            _view[FOE].x = pad[0];
            _view[ME].x = pad[2] - 3;
            _foe_y = pad[1];
            _me_y = pad[3];
        }

        int run();
        void candy(int slot, int levels, const char* candy_name);

    private:
        dialog& _talk;
        bn::optional<layer> _back;
        layer _ui;
        bn::sprite_text_generator _text;
        bn::sprite_text_generator _big;
        bn::sprite_ptr _cursor;
        bn::sprite_ptr _tag;
        bn::optional<bn::sprite_ptr> _net;
        bn::optional<bn::sprite_ptr> _caught_icon;
        int _net_kind = 0;
        double _net_dx = 0, _net_dy = 0, _net_angle = 0;
        int _backdrop;
        critter _foe;                  // the foe on the field
        critter _foes[6];              // a trainer's whole team (B.foes)
        int _foe_count = 1;
        int _foe_at = 0;               // which of _foes is out
        int _trainer;                  // trainer_data::TRAINERS index, -1 in the wild
        bool _rematch;                 // a boss rematch
        bn::optional<bn::sprite_ptr> _trainer_sprite;
        bn::vector<bn::sprite_ptr, 6> _balls;
        bn::optional<bn::sprite_palette_ptr> _ball_out_palette;
        int _me = 0;
        int _fought = 0;               // party slots that battled this foe (bits)
        int _stages[2][3] = {};
        int _runs = 0;
        int _result = -1;
        int _music = audio_info::SONG_WILD;   // musicForPlace(): wild, then victory once won, silence once lost
        int _last_action = 0;
        int _last_move[6] = {};
        int _foe_y, _me_y;
        int _shake_x = 0, _shake_y = 0;
        mon_view _view[2];
        double _shown_hp[2] = {};      // what the HP bars show (they drain smoothly)
        int _shown_xp = 0;             // XP bar width in pixels
        bool _choosing = false;        // waiting for a menu choice
        bool _box_shown[2] = {};
        text_sprites _box_text[2];
        text_sprites _panel_text;
        text_sprites _note_text;

        critter& me()
        {
            return game.party[_me];
        }

        critter& mon_of(int side)
        {
            return side == ME ? me() : _foe;
        }

        // ------------------------------------------------------------ frames, lines and waiting

        void frame()
        {
            ++game.play_frames;

            if(_talk.open())
            {
                _talk.update();
            }

            _apply_views();
            input::set_busy(! _choosing || _talk.open());   // test scripts: "T" talks through to the next choice
            sound::want(_music);
            sound::update();
            bn::core::update();
            input::update();
        }

        void wait(int n)
        {
            for(int i = 0; i < n; ++i)
            {
                frame();
            }
        }

        void talk(const bn::string_view* lines, int count, bool ask = false)
        {
            _talk.say_views(lines, count, ask);

            while(_talk.open())
            {
                frame();
            }
        }

        void talk(const bn::string_view& a)
        {
            talk(&a, 1);
        }

        void talk(const bn::string_view& a, const bn::string_view& b)
        {
            bn::string_view v[2] = { a, b };
            talk(v, 2);
        }

        bool ask(const bn::string_view& a)
        {
            talk(&a, 1, true);
            return _talk.answer();
        }

        // battle text that stays up by itself (fx.js showLine): how long it waits, in frames
        int show_line(const bn::string_view& text)
        {
            _talk.show_line(text);
            return frames(24 * text.size() + 380);
        }

        void hide_line()
        {
            if(_talk.open())
            {
                _talk.hide();
            }
        }

        static line cap(line s)
        {
            if(! s.empty() && s[0] >= 'a' && s[0] <= 'z')
            {
                s[0] = char(s[0] - 32);
            }

            return s;
        }

        static bn::string<24> upper(const char* s)
        {
            bn::string<24> out;

            for(; *s && ! out.full(); ++s)
            {
                out.push_back(*s >= 'a' && *s <= 'z' ? char(*s - 32) : *s);
            }

            return out;
        }

        [[nodiscard]] bool trainer() const
        {
            return _trainer >= 0;
        }

        const trainer_data::trainer& coach() const
        {
            return trainer_data::TRAINERS[_trainer];
        }

        // "PAPER BOY REID" (trainerFullName)
        line full_name() const
        {
            line n;
            const trainer_data::trainer& t = coach();

            if(*t.title)
            {
                n.append(t.title);
                n.push_back(' ');
            }

            n.append(upper(t.name));
            return n;
        }

        line battle_name(int side)
        {
            line n;

            if(side == FOE)
            {
                if(trainer())
                {
                    n.append(coach().name);
                    n.append("'s ");
                }
                else
                {
                    n.append("the wild ");
                }
            }

            n.append(critter_name(mon_of(side)));
            return n;
        }

        // ------------------------------------------------------------ drawing

        void _apply_views()
        {
            for(int side = 0; side < 2; ++side)
            {
                mon_view& v = _view[side];

                if(! v.sprite)
                {
                    continue;
                }

                bn::sprite_ptr& s = *v.sprite;
                s.set_visible(v.shown && ! v.blink_off && v.alpha > 0);
                double k = v.scale * v.shrink;
                // scaled from its feet (transform-origin 50% 95%): the center moves up as it grows
                int base_y = side == FOE ? _foe_y + 7 : _me_y;
                double cy = base_y - 36 * k + v.dy;
                s.set_position(int(v.x + v.dx) + _shake_x - 120, int(cy) + _shake_y - 80);
                s.set_scale(bn::fixed(2 * k < 0.05 ? 0.05 : 2 * k));
                bn::sprite_palette_ptr pal = s.palette();

                switch(v.tint)
                {
                case 1:
                    pal.set_fade(bn::color(31, 31, 31), bn::fixed(0.55));
                    break;

                case 2:
                    pal.set_fade(bn::color(31, 29, 12), bn::fixed(0.4));
                    break;

                case 3:
                    pal.set_fade(bn::color(4, 6, 16), bn::fixed(0.45));
                    break;

                case 4:
                    pal.set_fade(bn::color(31, 31, 31), bn::fixed(0.9));   // the catch's flash
                    break;

                default:
                    pal.set_fade(bn::color(0, 0, 0), 0);
                    break;
                }

                s.set_blending_enabled(v.alpha < 16);

                if(v.alpha < 16)
                {
                    bn::blending::set_transparency_alpha(bn::fixed(v.alpha) / 16);
                }
            }

            if(_net)
            {
                _net->set_position(int(NET_X + _net_dx) - 120, int(NET_Y + _net_dy) - 80);
                double a = _net_angle;

                while(a < 0)
                {
                    a += 360;
                }

                while(a >= 360)
                {
                    a -= 360;
                }

                _net->set_rotation_angle(bn::fixed(a));
            }
        }

        void set_sprite(int side)
        {
            critter& m = mon_of(side);
            int art = art_of(m);
            mon_view& v = _view[side];
            v.sprite.reset();
            v.sprite = side == FOE ? mon_art::FRONT[art]->create_sprite(0, 0) : mon_art::BACK[art]->create_sprite(0, 0);
            v.sprite->set_bg_priority(side == FOE ? 2 : 3);   // the foe over its box; your box over your critter
            v.scale = (side == FOE ? mon_art::SCALE_FOE[art] : mon_art::SCALE_ME[art]) / 100.0;
            v.dx = v.dy = 0;
            v.shrink = 1;
            v.tint = 0;
            v.alpha = 16;
            v.blink_off = false;
            _apply_views();
        }

        void text_at(text_sprites& out, int x, int y, const bn::string_view& s, const bn::sprite_palette_item& pal = INK_PALETTE)
        {
            _text.set_palette_item(pal);
            _text.generate_top_left(x, y, s, out);
            _text.set_palette_item(INK_PALETTE);
        }

        void text_right(text_sprites& out, int right, int y, const bn::string_view& s)
        {
            text_at(out, right - _text.width(s), y, s);
        }

        void draw_bar(int bar, int color, int w)
        {
            const battle_gfx::bar& b = battle_gfx::BARS[bar];
            w = bn::clamp(w, 0, b.width);
            const uint16_t* row = b.tiles + (color * (b.width + 1) + w) * b.count;

            for(int i = 0; i < b.count; ++i)
            {
                _ui.put(b.cells[i], row[i]);
            }
        }

        void draw_hp(int side)
        {
            critter& m = mon_of(side);
            int max = max_hp(m);
            double hp = _shown_hp[side];
            double pct = bn::max(0.0, bn::min(100.0, hp / max * 100));
            int color = pct > 50 ? 0 : pct > 20 ? 1 : 2;
            int w = int(pct * 68 / 100 + 0.5);

            if(hp >= 1 && w == 0)
            {
                w = 1;   // a sliver while it has a whole HP left (not while the bar is still draining to 0)
            }

            draw_bar(side == FOE ? battle_gfx::BAR_FOE_HP : battle_gfx::BAR_ME_HP, color, w);

            if(side == ME)
            {
                draw_box_text(ME);
            }
        }

        void draw_box_text(int side)
        {
            critter& m = mon_of(side);
            text_sprites& t = _box_text[side];
            t.clear();
            bn::string<16> lv("Lv");
            lv.append(bn::to_string<4>(m.level));

            if(side == FOE)
            {
                bn::string<24> name = upper(critter_name(m));
                text_at(t, 19, 14, name);
                text_right(t, 101, 14, lv);

                // a small net when you've already caught one like it (engine.js caughtIcon)
                if(! trainer() && caught_like(m))
                {
                    if(! _caught_icon)
                    {
                        _caught_icon = bn::sprite_items::net.create_sprite(0, 0);
                        _caught_icon->set_scale(bn::fixed(0.5));
                        _caught_icon->set_bg_priority(1);
                    }

                    _caught_icon->set_position(19 + _text.width(name) + 2 + 4 - 120, 14 + 3 - 80);
                    _caught_icon->set_visible(true);
                }
                else if(_caught_icon)
                {
                    _caught_icon->set_visible(false);
                }
            }
            else
            {
                text_at(t, 141, 73, upper(critter_name(m)));
                text_right(t, 223, 73, lv);
                bn::string<16> num = bn::to_string<6>(bn::max(0, int(_shown_hp[ME] + 0.5)));
                num.push_back('/');
                num.append(bn::to_string<6>(max_hp(m)));
                text_right(t, 223, 89, num);
            }
        }

        // caught one like it: for critters that grow up, this phase (GAME.caughtPh)
        static bool caught_like(const critter& m)
        {
            if(mon_data::MON_LIST[m.species].phases)
            {
                return game.caught_ph & (uint64_t(1) << guide_index(m.species, m.phase));
            }

            return game.caught & (uint64_t(1) << m.species);
        }

        void draw_xp(int w)
        {
            _shown_xp = w;
            draw_bar(battle_gfx::BAR_XP, 0, w);
        }

        int xp_width(const critter& m)
        {
            int lo = xp_for(m.level), hi = xp_for(m.level + 1);
            double pct = bn::max(0.0, bn::min(100.0, double(m.xp - lo) / (hi - lo) * 100));
            return int(pct * 80 / 100 + 0.5);
        }

        void show_box(int side, bool show)
        {
            _box_shown[side] = show;
            const battle_gfx::element& e = battle_gfx::ELEMENTS[side == FOE ? battle_gfx::FOE_BOX : battle_gfx::ME_BOX];

            for(int i = 0; i < e.count; ++i)
            {
                _ui.put(e.cells[i].at, show ? e.cells[i].tile : 0);
            }

            if(! show)
            {
                _box_text[side].clear();

                if(side == FOE && _caught_icon)
                {
                    _caught_icon->set_visible(false);
                }

                return;
            }

            _shown_hp[side] = mon_of(side).hp;
            draw_hp(side);
            draw_box_text(side);

            if(side == ME)
            {
                draw_xp(xp_width(me()));
            }
        }

        void refresh_boxes()
        {
            for(int side = 0; side < 2; ++side)
            {
                if(_box_shown[side])
                {
                    show_box(side, true);
                }
            }
        }

        // HP bars drain (or fill) smoothly and the HP number counts along with them
        void animate_hp(int side, int from, int to)
        {
            int max = max_hp(mon_of(side));

            if(from == to)
            {
                refresh_boxes();
                return;
            }

            int ms = bn::min(1500, bn::max(400, (to > from ? to - from : from - to) * 1800 / max));
            int n = frames(ms);

            for(int i = 1; i <= n; ++i)
            {
                _shown_hp[side] = from + double(to - from) * i / n;
                draw_hp(side);
                frame();
            }
        }

        void fill_xp(int w)
        {
            int from = _shown_xp;
            int n = frames(400);   // the bar's CSS transition, then a beat (fillXp waits 600 ms)

            for(int i = 1; i <= n; ++i)
            {
                draw_xp(from + (w - from) * i / n);
                frame();
            }

            wait(frames(200));
        }

        // ------------------------------------------------------------ animations

        static double ease_out(double t)
        {
            return 1 - (1 - t) * (1 - t);
        }

        static double ease_in(double t)
        {
            return t * t;
        }

        void slide(int side, double from, double to, int ms, bool out)
        {
            int n = frames(ms);

            for(int i = 1; i <= n; ++i)
            {
                double t = double(i) / n;
                _view[side].dx = from + (to - from) * (out ? ease_in(t) : ease_out(t));
                frame();
            }
        }

        // taking damage: knocked side to side, blinking, with a white flash (fx.js hitFx)
        void hit_fx(int side)
        {
            constexpr double STEPS[10][3] = { { 0, 1, 0 }, { 0.1, 0, 6 }, { 0.2, 1, -5 }, { 0.3, 0, 4 }, { 0.4, 1, -3 },
                                              { 0.5, 0, 2 }, { 0.62, 1, 0 }, { 0.75, 0, 0 }, { 0.87, 1, 0 }, { 1, 1, 0 } };
            mon_view& v = _view[side];
            int n = frames(520);

            for(int i = 0; i <= n; ++i)
            {
                double t = double(i) / n;
                int k = 0;

                while(k + 1 < 10 && STEPS[k + 1][0] <= t)
                {
                    ++k;
                }

                bool on = STEPS[k][1] > 0;
                v.blink_off = ! on;
                v.dx = STEPS[k][2] * 0.8;   // percent of the 80 px sprite
                v.tint = on && t > 0 && t < 1 ? 1 : 0;
                frame();
            }

            v.blink_off = false;
            v.dx = 0;
            v.tint = 0;
        }

        void lunge_fx(int side)
        {
            double tx = side == FOE ? -9.6 : 8, ty = side == FOE ? 6.4 : -6.4;
            int n = frames(260);

            for(int i = 1; i <= n; ++i)
            {
                double t = double(i) / n;
                double k = t < 0.5 ? t * 2 : (1 - t) * 2;
                k = k * k * (3 - 2 * k);   // ease-in-out
                _view[side].dx = tx * k;
                _view[side].dy = ty * k;
                frame();
            }

            _view[side].dx = _view[side].dy = 0;
        }

        // engine.js battleBackdrop: after dusk the backdrop gets the night wash, lighter than outside so it stays
        // readable (multiplied by shadeTint, lifted 35% toward white); as a fade, like the overworld's
        // the backdrop layer (12 palette banks): built at the start, freed while the TEAM page is up
        void build_back()
        {
            _back.emplace(bn::span<const bn::color>(battle_gfx::BG_PALETTES[_backdrop]), battle_bg_tiles_bin,
                          battle_gfx::BG_TILES[_backdrop][0], battle_gfx::BG_TILES[_backdrop][1], 3);
            night_shade();

            for(int i = 0; i < 600; ++i)
            {
                _back->put(i, battle_gfx::BG_CELLS[_backdrop][i]);
            }

            _back->set_offset(_shake_x, _shake_y);
        }

        void night_shade()
        {
            int k = bn::min(1000, darkness_permille() * 1000 / 550);

            if(k <= 0)
            {
                return;
            }

            constexpr int DUSK[3] = { 244, 196, 160 }, NIGHT[3] = { 42, 52, 112 };
            int t[3];

            for(int c = 0; c < 3; ++c)
            {
                t[c] = k < 500 ? 255 + (DUSK[c] - 255) * k / 500 : DUSK[c] + (NIGHT[c] - DUSK[c]) * (k - 500) / 500;
                t[c] = 255 - (255 - t[c]) * 65 / 100;
            }

            int low = bn::min(t[0], bn::min(t[1], t[2]));
            int i = 255 - low;
            int f[3];

            for(int c = 0; c < 3; ++c)
            {
                f[c] = i ? (t[c] - low) * 31 / i : 0;
            }

            _back->set_fade(bn::color(f[0], f[1], f[2]), bn::fixed(i) / 255);
        }

        // fx.js screenShake: the field jolts side to side (260 ms; translate by percent of the 240x160 screen)
        void shake_at(int ms)
        {
            constexpr int KEYS[5][2] = { { 0, 0 }, { -36, 16 }, { 36, -16 }, { -24, 0 }, { 0, 0 } };   // tenths of a pixel
            int x = 0, y = 0;

            if(ms >= 0 && ms < 260)
            {
                int k = ms * 4 / 260, r = ms * 4 % 260;
                x = (KEYS[k][0] * (260 - r) + KEYS[k + 1][0] * r) / 2600;
                y = (KEYS[k][1] * (260 - r) + KEYS[k + 1][1] * r) / 2600;
            }

            _shake_x = x;
            _shake_y = y;
            _back->set_offset(x, y);
            _ui.set_offset(x, y);
        }

        // fx.js playMoveFx: the move's own animation, from the web game's drawing code, frame by frame
        void move_fx(int key, int side)
        {
            const fx_data::move_fx& f = fx_data::MOVE_FX[key][side == ME ? 0 : 1];
            const auto* colors = reinterpret_cast<const bn::color*>(fx_data::PALETTES[key][side == ME ? 0 : 1]);
            bn::optional<bn::sprite_palette_ptr> pal =
                bn::sprite_palette_ptr::create_optional(bn::sprite_palette_item(bn::span<const bn::color>(colors, 16), bn::bpp_mode::BPP_4));

            if(! pal)
            {
                wait(f.frame_count * 2 + 2);
                return;
            }

            bn::vector<bn::sprite_tiles_ptr, FX_POOL> tiles;
            bn::vector<bn::sprite_ptr, FX_POOL> sprites;
            const auto* all_tiles = reinterpret_cast<const bn::tile*>(fx_tiles_bin);
            int ms_total = (f.frame_count + 1) * 1000 / 30;
            int shake_from = ms_total * 45 / 100;   // setTimeout(screenShake, ms * 0.45)
            bool tinted = false;

            for(int i = 0; i <= f.frame_count; ++i)
            {
                int n = 0, strength = 0, color = 0;
                const uint8_t* cell = nullptr;

                if(i < f.frame_count)
                {
                    const uint8_t* fr = fx_frames_bin + (f.first_frame + i) * 6;
                    int first = fr[0] | (fr[1] << 8);
                    n = bn::min(int(fr[2]), FX_POOL);
                    strength = fr[3];
                    color = fr[4] | (fr[5] << 8);
                    cell = fx_cells_bin + first * 10;
                }

                // a flash or a dim: the whole screen fades toward its color
                if(strength || tinted)
                {
                    bn::color c(color & 31, (color >> 5) & 31, (color >> 10) & 31);
                    bn::fixed k = bn::fixed(strength) / 255;
                    bn::bg_palettes::set_fade(c, k);
                    bn::sprite_palettes::set_fade(c, k);
                    tinted = strength > 0;
                }

                for(int s = 0; s < n; ++s, cell += 10)
                {
                    if(s == sprites.size())
                    {
                        if(tiles.size() == s)
                        {
                            bn::optional<bn::sprite_tiles_ptr> t = bn::sprite_tiles_ptr::create_optional(
                                bn::sprite_tiles_item(bn::span<const bn::tile>(fx_buffer[s], 4), bn::bpp_mode::BPP_4));

                            if(! t)
                            {
                                break;
                            }

                            tiles.push_back(bn::move(*t));
                        }

                        bn::optional<bn::sprite_ptr> sp = bn::sprite_ptr::create_optional(
                            0, 0, bn::sprite_shape_size(bn::sprite_shape::SQUARE, bn::sprite_size::NORMAL), tiles[s], *pal);

                        if(! sp)
                        {
                            break;
                        }

                        sp->set_bg_priority(1);   // over the critters, under the battle text (the canvas's z-index)
                        sprites.push_back(bn::move(*sp));
                    }

                    for(int t = 0; t < 4; ++t)
                    {
                        fx_buffer[s][t] = all_tiles[cell[2 + t * 2] | (cell[3 + t * 2] << 8)];
                    }

                    tiles[s].reload_tiles_ref();
                    sprites[s].set_position(cell[0] * 16 + 8 + _shake_x - 120, cell[1] * 16 + 8 + _shake_y - 80);
                    sprites[s].set_visible(true);
                }

                for(int s = n; s < sprites.size(); ++s)
                {
                    sprites[s].set_visible(false);
                }

                for(int k = 0; k < 2; ++k)
                {
                    if(f.shake)
                    {
                        shake_at((i * 2 + k) * 1000 / 60 - shake_from);
                    }

                    frame();
                }
            }

            if(f.shake)
            {
                shake_at(-1);
            }

            bn::bg_palettes::set_fade(bn::color(0, 0, 0), 0);
            bn::sprite_palettes::set_fade(bn::color(0, 0, 0), 0);
        }

        // a stat change: a dip and a dark tint, or a hop and a glow (twice)
        void stat_fx(int side, bool up)
        {
            sound::play(up ? sound::fx::SFX_STAT_UP : sound::fx::SFX_STAT_DOWN);
            mon_view& v = _view[side];
            int n = frames(640);

            for(int i = 1; i <= n; ++i)
            {
                double t = double(i) / n * 2;
                double k = t - int(t);
                k = k < 0.5 ? k * 2 : (1 - k) * 2;
                v.dy = (up ? -3.2 : 3.2) * k;
                v.tint = k > 0.3 ? (up ? 2 : 3) : 0;
                frame();
            }

            v.dy = 0;
            v.tint = 0;
        }

        // a knockout: the HP bar shows empty, for a beat, before the critter faints
        void empty_bar(int side)
        {
            _shown_hp[side] = 0;

            if(_box_shown[side])
            {
                draw_hp(side);
                wait(frames(300));
            }
        }

        void faint_fx(int side)
        {
            mon_view& v = _view[side];
            int n = frames(400);

            for(int i = 1; i <= n; ++i)
            {
                double t = double(i) / n;
                v.dy = (side == FOE ? 32 : 48) * t;
                v.alpha = 16 - 16 * i / n;
                frame();
            }

            v.shown = false;
            v.alpha = 16;
            v.dy = 0;
            wait(frames(50));
        }

        // ------------------------------------------------------------ the trainer

        // the trainer's battle sprite stands where their critter's box would be in the way (showTrainer): it
        // slides in from the right (.e-trainer.in, foe-in .38s ease-out)
        void show_trainer()
        {
            show_box(FOE, false);

            if(! _trainer_sprite)
            {
                _trainer_sprite = coach().art.create_sprite(0, 0);
                _trainer_sprite->set_bg_priority(2);
            }

            const int* pad = battle_gfx::PADS[_backdrop];
            int x = pad[0], y = pad[1] - 23;   // left fx - 32, top fy - 55: the 64x64 sprite's center
            int n = frames(380);

            for(int i = 1; i <= n; ++i)
            {
                double t = double(i) / n;
                double e = 1 - (1 - t) * (1 - t);   // ease-out
                _trainer_sprite->set_position(int(x + 38 * (1 - e)) - 120, y - 80);
                _trainer_sprite->set_visible(true);
                frame();
            }
        }

        // ...and steps back out to the right (.e-trainer.out, .3s ease-in)
        void hide_trainer()
        {
            if(! _trainer_sprite || ! _trainer_sprite->visible())
            {
                return;
            }

            const int* pad = battle_gfx::PADS[_backdrop];
            int x = pad[0], y = pad[1] - 23;
            int n = frames(320);

            for(int i = 1; i <= n; ++i)
            {
                double t = double(i) / n;
                _trainer_sprite->set_position(int(x + 38 * t * t) - 120, y - 80);
                frame();
            }

            _trainer_sprite.reset();   // free its palette and tiles: show_trainer makes it again if needed
        }

        // the trainer's critters as little nets (.b-balls), grayed out once they faint
        void draw_balls()
        {
            if(! trainer())
            {
                return;
            }

            if(! _ball_out_palette)
            {
                // grayscale(1) brightness(.9)
                const bn::sprite_palette_item& item = bn::sprite_items::net.palette_item();
                bn::color gray[16];
                bn::span<const bn::color> cols = item.colors_ref();

                for(int i = 0; i < cols.size() && i < 16; ++i)
                {
                    const bn::color& c = cols[i];
                    int v = (c.red() * 30 + c.green() * 59 + c.blue() * 11) * 9 / 1000;
                    gray[i] = bn::color(v, v, v);
                }

                _ball_out_palette = bn::sprite_palette_ptr::create(
                            bn::sprite_palette_item(bn::span<const bn::color>(gray, cols.size()), item.bpp()));
            }

            _balls.clear();

            for(int i = 0; i < _foe_count; ++i)
            {
                // left 6%, top 25%: 8 px nets with a 2.4 px gap
                bn::sprite_ptr b = bn::sprite_items::net.create_sprite(14 + i * 10 + 4 - 120, 40 + 4 - 80);
                b.set_scale(bn::fixed(0.5));
                b.set_bg_priority(1);

                if((i == _foe_at ? _foe.hp : _foes[i].hp) <= 0)
                {
                    b.set_palette(*_ball_out_palette);
                }

                _balls.push_back(bn::move(b));
            }
        }

        // the trainer sends out a critter: it slides in from the right with its box (sendOut("foe"))
        void foe_in()
        {
            mark_seen(_foe.species, _foe.phase);
            _stages[FOE][ATK] = _stages[FOE][DEF] = _stages[FOE][SPD] = 0;
            _fought = 1 << _me;
            set_sprite(FOE);
            _view[FOE].shown = true;
            show_box(FOE, true);
            sound::play(sound::fx::SFX_SENDOUT);
            slide(FOE, 136, 0, 400, false);
        }

        // ------------------------------------------------------------ the panel

        void clear_panel()
        {
            _ui.clear_rows(14, 19);
            _panel_text.clear();
            _note_text.clear();
            _cursor.set_visible(false);
            _tag.set_visible(false);
        }

        void draw_panel(int element)
        {
            clear_panel();
            const battle_gfx::element& e = battle_gfx::ELEMENTS[element];

            for(int i = 0; i < e.count; ++i)
            {
                _ui.put(e.cells[i].at, e.cells[i].tile);
            }
        }

        void cursor_at(int x, int y)
        {
            // "▶" in red, just left of the choice
            _cursor.set_position(x - 6 - 120, y + 4 - 80);
            _cursor.set_visible(true);
        }

        // words wrapped to a width, up to max_rows rows
        // returns how many rows it took
        int wrap_text(text_sprites& out, int x, int y, int width, int row_h, int max_rows, const char* s,
                      const bn::sprite_palette_item& pal = INK_PALETTE)
        {
            bn::string<48> row;
            int rows = 0;
            const char* p = s;

            while(*p && rows < max_rows)
            {
                const char* w = p;

                while(*w && *w != ' ')
                {
                    ++w;
                }

                bn::string<48> test = row;

                if(! test.empty())
                {
                    test.push_back(' ');
                }

                for(const char* c = p; c < w && ! test.full(); ++c)
                {
                    test.push_back(*c);
                }

                if(! row.empty() && _text.width(test) > width)
                {
                    text_at(out, x, y + rows * row_h, row, pal);
                    ++rows;
                    row.clear();

                    for(const char* c = p; c < w && ! row.full(); ++c)
                    {
                        row.push_back(*c);
                    }
                }
                else
                {
                    row = test;
                }

                p = *w ? w + 1 : w;
            }

            if(! row.empty() && rows < max_rows)
            {
                text_at(out, x, y + rows * row_h, row, pal);
                ++rows;
            }

            return rows;
        }

        // a 2x2 grid of choices inside a box (.b-grid: padding 1% 3% 1% 7%)
        void grid_spot(const rect& r, int i, int& x, int& y)
        {
            int left = r.x0 + 2 + 8, top = r.y0 + 2;
            int cw = (r.x1 - r.x0 - 4 - 8 - 4) / 2, ch = (r.y1 - r.y0 - 4) / 2;
            x = left + (i & 1) * cw;
            y = top + (i >> 1) * ch + (ch - 8) / 2;
        }

        static constexpr const char* ACTIONS[4] = { "FIGHT", "BAG", "TEAM", "RUN" };

        // a choice in a grid cell: too wide for the cell, it wraps onto two lines at a space
        // the normal (dialog) font, its caps lined up with the small font's at y
        void big_text(int x, int y, const bn::string_view& s, const bn::sprite_palette_item& pal = INK_PALETTE)
        {
            _big.set_palette_item(pal);
            _big.generate_top_left(x, y - 3, s, _panel_text);
        }

        // a move in the grid: in the normal font when it fits its column, else in the small font (never wrapped)
        void cell_text(int x, int y, int room, const char* name, const bn::sprite_palette_item& pal)
        {
            bn::string_view all(name);

            if(_big.width(all) <= room)
            {
                big_text(x, y, all, pal);
            }
            else
            {
                text_at(_panel_text, x, y, all, pal);
            }
        }

        void render_actions(int cur)
        {
            draw_panel(battle_gfx::PANEL_ACTIONS);
            big_text(ACT_MSG.x0 + 7, ACT_MSG.y0 + 6, "What will");
            bn::string<32> who = upper(critter_name(me()));
            who.append(" do?");
            big_text(ACT_MSG.x0 + 7, ACT_MSG.y0 + 21, who);

            for(int i = 0; i < 4; ++i)
            {
                int x, y;
                grid_spot(ACT_GRID, i, x, y);
                big_text(x, y, ACTIONS[i]);

                if(i == cur)
                {
                    cursor_at(x, y);
                }
            }
        }

        void render_moves(int cur)
        {
            draw_panel(battle_gfx::PANEL_MOVES);
            critter& m = me();

            for(int i = 0; i < 4; ++i)
            {
                int x, y;
                grid_spot(MOVE_GRID, i, x, y);

                if(i < m.move_count)
                {
                    // room: up to the other column's cursor, or the box's edge
                    cell_text(x, y, i & 1 ? MOVE_GRID.x1 - 2 - x : 62, MOVE_LIST[m.moves[i]].name,
                              m.pp[i] > 0 ? INK_PALETTE : GRAY_PALETTE);
                }
                else
                {
                    text_at(_panel_text, x, y, "-", GRAY_PALETTE);
                }

                if(i == cur)
                {
                    cursor_at(x, y);
                }
            }

            if(cur < m.move_count)
            {
                const move& mv = MOVE_LIST[m.moves[cur]];
                int x = MOVE_INFO.x0 + 7, y = MOVE_INFO.y0 + 4;
                bn::string<24> pp("PP ");
                pp.append(bn::to_string<4>(m.pp[cur]));
                pp.push_back('/');
                pp.append(bn::to_string<4>(mv.pp));
                text_at(_panel_text, x, y, pp);
                // the type's tag, and its power beside it
                _tag.set_tiles(bn::sprite_items::type_tags.tiles_item(), mv.type);
                _tag.set_position(x + 32 - 120, y + 11 + 16 - 80);
                _tag.set_visible(true);
                int tag_w = _text.width(TYPE_NAMES[mv.type]) + 5;
                bn::string<16> pow;

                if(mv.power)
                {
                    pow.append("POW ");
                    pow.append(bn::to_string<4>(mv.power));
                }
                else
                {
                    pow.append("STATUS");
                }

                text_at(_panel_text, x + tag_w + 3, y + 13, pow, BLUE_PALETTE);
            }

            text_at(_panel_text, MOVE_INFO.x0 + 7, MOVE_INFO.y1 - 10, "B: back", GRAY_PALETTE);
        }

        int bag_items(int* out)
        {
            int n = 0;

            for(int k : BAG_CHOICES)
            {
                if(game.bag[k] > 0 && (! ITEM_LIST[k].net || ! trainer()))
                {
                    out[n++] = k;
                }
            }

            return n;
        }

        // a list of rows in a box, scrolled so the cursor shows (4 rows)
        void list_rows(const rect& r, int count, int cur, int& first, int ROWS = 4)
        {
            if(cur < first)
            {
                first = cur;
            }
            else if(cur >= first + ROWS)
            {
                first = cur - ROWS + 1;
            }

            (void) r;
            (void) count;
        }

        void render_bag(int cur, int& first)
        {
            draw_panel(battle_gfx::PANEL_BAG);
            int items[6];
            int n = bag_items(items);

            if(! n)
            {
                text_at(_panel_text, BAG_LIST.x0 + 10, BAG_LIST.y0 + 5, "Nothing usable.");
            }

            list_rows(BAG_LIST, n, cur, first);

            for(int i = first; i < n && i < first + 4; ++i)
            {
                int y = BAG_LIST.y0 + 4 + (i - first) * 9;
                text_at(_panel_text, BAG_LIST.x0 + 10, y, ITEM_LIST[items[i]].name);
                bn::string<8> count("x");
                count.append(bn::to_string<4>(game.bag[items[i]]));
                text_right(_panel_text, BAG_LIST.x1 - 6, y, count);

                if(i == cur)
                {
                    cursor_at(BAG_LIST.x0 + 10, y);
                }
            }

            int rows = 0;

            if(cur < n)
            {
                // the whole description: it takes the hint's line when it needs a fourth
                rows = wrap_text(_panel_text, BAG_INFO.x0 + 6, BAG_INFO.y0 + 3, BAG_INFO.x1 - BAG_INFO.x0 - 10, 8, 4,
                                 ITEM_LIST[items[cur]].desc);
            }

            if(rows <= 3)
            {
                text_at(_panel_text, BAG_INFO.x0 + 6, BAG_INFO.y1 - 10, "B: back", GRAY_PALETTE);
            }
        }

        // the team (a list in one wide box), for TEAM, a healing item's target, and the next critter after a faint
        // a short note in red where the panel's text is (battle.js flashNote)
        void flash_note(const bn::string_view& text)
        {
            draw_panel(battle_gfx::PANEL_FULL);
            text_at(_panel_text, FULL.x0 + 10, FULL.y0 + 15, text, RED_PALETTE);
            wait(frames(1100));
            clear_panel();
        }

        // ------------------------------------------------------------ choosing what to do

        enum act_type { DO_MOVE, DO_ITEM, DO_SWITCH, DO_RUN };

        // sets a flag for as long as it lives
        struct chooser
        {
            bool& flag;
            bool old;

            explicit chooser(bool& f) : flag(f), old(f)
            {
                flag = true;
            }

            ~chooser()
            {
                flag = old;
            }
        };

        static constexpr int STRUGGLE = -1;   // a DO_MOVE with no PP left anywhere

        struct action
        {
            int type;
            int arg;      // move slot, item, party slot
            int target;   // the healing item's critter
        };

        static bool moved(int& cur, int n, bool grid)
        {
            int c = cur;

            if(grid)
            {
                if(input::left_pressed() || input::right_pressed())
                {
                    c ^= 1;
                }

                if(input::up_pressed() || input::down_pressed())
                {
                    c ^= 2;
                }
            }
            else if(n)
            {
                if(input::up_pressed())
                {
                    c = (c + n - 1) % n;
                }
                else if(input::down_pressed())
                {
                    c = (c + 1) % n;
                }
            }

            if(c != cur)
            {
                cur = c;
                return true;
            }

            return false;
        }

        // pick a critter from the team; -1 = backed out (not allowed when forced)
        int choose_team(const char* hint, bool forced, int item)
        {
            // the TEAM page, over the battle (a full-screen party page)
            clear_panel();

            // free the field's palettes while the page is up (the page's six icons need sprite palettes too):
            // the backdrop, both critters, the trainer and the foe's team nets
            bool had[2];

            for(int side = 0; side < 2; ++side)
            {
                had[side] = _view[side].sprite.has_value();
                _view[side].sprite.reset();
            }

            bool had_trainer = _trainer_sprite.has_value();
            bn::fixed_point trainer_at;
            bool trainer_shown = false;

            if(had_trainer)
            {
                trainer_at = _trainer_sprite->position();
                trainer_shown = _trainer_sprite->visible();
                _trainer_sprite.reset();
            }

            bool had_balls = ! _balls.empty();
            _balls.clear();
            _caught_icon.reset();
            _net.reset();
            _box_text[ME].clear();
            _box_text[FOE].clear();
            _note_text.clear();
            _ball_out_palette.reset();
            _back.reset();
            bn::core::update();   // VRAM is freed at the next update
            int pick = run_team_pick(_talk, hint, _me, forced, item);
            build_back();

            for(int side = 0; side < 2; ++side)
            {
                if(had[side])
                {
                    int art = art_of(mon_of(side));
                    _view[side].sprite = side == FOE ? mon_art::FRONT[art]->create_sprite(0, 0) : mon_art::BACK[art]->create_sprite(0, 0);
                    _view[side].sprite->set_bg_priority(side == FOE ? 2 : 3);
                }
            }

            _apply_views();

            if(had_trainer)
            {
                _trainer_sprite = coach().art.create_sprite(trainer_at);
                _trainer_sprite->set_bg_priority(2);
                _trainer_sprite->set_visible(trainer_shown);
            }

            if(had_balls)
            {
                draw_balls();
            }

            for(int side = 0; side < 2; ++side)
            {
                if(_box_shown[side])
                {
                    draw_box_text(side);
                }
            }

            return pick;
        }

        action choose_action()
        {
            int ui = 0;   // 0 actions, 1 moves, 2 bag
            int cur = _last_action, first = 0;
            render_actions(cur);
            chooser busy(_choosing);

            while(true)
            {
                frame();
                critter& m = me();

                if(input::b_pressed() && ui != 0)
                {
                    ui = 0;
                    cur = _last_action;
                    render_actions(cur);
                    continue;
                }

                if(ui == 0)
                {
                    if(moved(cur, 4, true))
                    {
                        render_actions(cur);
                    }
                    else if(input::a_pressed())
                    {
                        _last_action = cur;

                        bool any_pp = false;

                        for(int k = 0; k < m.move_count; ++k)
                        {
                            any_pp |= m.pp[k] > 0;
                        }

                        if(cur == 0 && ! any_pp)
                        {
                            // no PP on any move: a plain Tackle that costs nothing, so a battle can't get stuck
                            // (the web game had no way out here)
                            clear_panel();
                            return action { DO_MOVE, STRUGGLE, 0 };
                        }

                        if(cur == 0)
                        {
                            ui = 1;
                            cur = _last_move[_me] < m.move_count ? _last_move[_me] : 0;
                            render_moves(cur);
                        }
                        else if(cur == 1)
                        {
                            ui = 2;
                            cur = 0;
                            first = 0;
                            render_bag(cur, first);
                        }
                        else if(cur == 2)
                        {
                            int pick = choose_team("Switch critters?", false, PICK_SWITCH);

                            if(pick >= 0)
                            {
                                clear_panel();
                                return action { DO_SWITCH, pick, 0 };
                            }

                            cur = _last_action;
                            render_actions(cur);
                        }
                        else
                        {
                            clear_panel();
                            return action { DO_RUN, 0, 0 };
                        }
                    }
                }
                else if(ui == 1)
                {
                    if(moved(cur, 4, true))
                    {
                        render_moves(cur);
                    }
                    else if(input::a_pressed() && cur < m.move_count)
                    {
                        if(m.pp[cur] <= 0)
                        {
                            flash_note("No PP left for that move!");
                            render_moves(cur);
                        }
                        else
                        {
                            _last_move[_me] = cur;
                            clear_panel();
                            return action { DO_MOVE, cur, 0 };
                        }
                    }
                }
                else
                {
                    int items[6];
                    int n = bag_items(items);

                    if(moved(cur, n, false))
                    {
                        render_bag(cur, first);
                    }
                    else if(input::a_pressed() && cur < n)
                    {
                        int k = items[cur];

                        if(ITEM_LIST[k].heal)
                        {
                            // which critter? (one on the bench still costs the turn)
                            int target = choose_team("Use on which critter?", false, k);

                            if(target >= 0)
                            {
                                clear_panel();
                                return action { DO_ITEM, k, target };
                            }

                            render_bag(cur, first);
                        }
                        else if(ITEM_LIST[k].net && game.party.full() && game.box.full())
                        {
                            // nowhere to keep a catch: don't throw (it would be lost)
                            clear_panel();
                            talk("Your CRITTER BOX is full! Make room on your computer first.");
                            render_bag(cur, first);
                        }
                        else
                        {
                            clear_panel();
                            return action { DO_ITEM, k, _me };
                        }
                    }
                }
            }
        }

        // ------------------------------------------------------------ the rules

        double stat(int side, int key)
        {
            critter& m = mon_of(side);
            stats s = stats_at(m.species, m.level, m.phase);
            int base = key == ATK ? s.atk : key == DEF ? s.def : s.spd;
            int st = _stages[side][key];
            return base * (st >= 0 ? (2.0 + st) / 2 : 2.0 / (2 - st));
        }

        static double effectiveness(int move_type, int species)
        {
            const mon& d = MON_LIST[species];
            double k = TYPE_CHART[move_type][d.type1] / 2.0;

            if(d.type2 != NONE)
            {
                k *= TYPE_CHART[move_type][d.type2] / 2.0;
            }

            return k;
        }

        static bool has_type(int species, int type)
        {
            const mon& d = MON_LIST[species];
            return d.type1 == type || d.type2 == type;
        }

        static int ability_flags(int species)
        {
            return ABILITY_LIST[MON_LIST[species].ability].flags;
        }

        void use_move(int side, int slot)
        {
            int other = 1 - side;
            critter& user = mon_of(side);
            critter& target = mon_of(other);
            bool struggle = slot == STRUGGLE;

            if(struggle)
            {
                line none = cap(battle_name(side));
                none.append(" has no moves left!");
                talk(none);
                slot = 0;
            }

            int key = struggle ? MV_TACKLE : user.moves[slot];
#ifdef TEST_MOVE
            if(side == ME)
            {
                key = TEST_MOVE;   // test builds: show this move's animation
            }
#endif
            const move& mv = MOVE_LIST[key];

#ifdef TEST_MOVE
            if(user.pp[slot] > 0 && side != ME)   // (test builds: long test fights never run out)
#else
            if(user.pp[slot] > 0 && ! struggle)
#endif
            {
                --user.pp[slot];
            }

            line used = cap(battle_name(side));
            used.append(" used ");
            used.append(upper(mv.name));
            used.push_back('!');
            int hold = show_line(used);   // stays up while the move plays
            wait(hold);
            int acc_bonus = (ability_flags(user.species) & AB_ACC) ? 10 : 0;

            if(rnd() * 100 >= mv.acc + acc_bonus)
            {
                line miss = cap(battle_name(side));
                miss.append("'s attack missed!");
                sound::play(sound::fx::SFX_MISS);
                talk(miss);
                return;
            }

            if(! mv.power)
            {
                // status moves: the move's animation, then the stat change on whoever it hits
                move_fx(key, side);

                if(mv.effect == FX_HEAL)
                {
                    int max = max_hp(user);

                    if(user.hp >= max)
                    {
                        talk("But its HP is already full!");
                        return;
                    }

                    int before = user.hp;
                    user.hp = int16_t(bn::min(max, user.hp + (max + 1) / 2));
                    animate_hp(side, before, user.hp);
                    wait(frames(200));
                    line got = cap(battle_name(side));
                    got.append(" got some HP back!");
                    talk(got);
                    return;
                }

                bool lower = mv.effect == FX_LOWER_ATK || mv.effect == FX_LOWER_DEF || mv.effect == FX_LOWER_SPD;
                int k = mv.effect == FX_LOWER_ATK || mv.effect == FX_RAISE_ATK ? ATK
                      : mv.effect == FX_LOWER_DEF || mv.effect == FX_RAISE_DEF ? DEF : SPD;
                int who = lower ? other : side;
                int& s = _stages[who][k];
                constexpr const char* STAT_NAMES[3] = { "Attack", "Defense", "Speed" };
                line said = cap(battle_name(who));
                said.append("'s ");
                said.append(STAT_NAMES[k]);

                if((lower && s <= -6) || (! lower && s >= 6))
                {
                    said.append(lower ? " won't go any lower!" : " won't go any higher!");
                    talk(said);
                    return;
                }

                s += lower ? -1 : 1;
                stat_fx(who, ! lower);
                said.append(lower ? " fell!" : " rose!");
                talk(said);
                return;
            }

            // damaging moves
            double atk = stat(side, ATK), def = stat(other, DEF);
            double dmg = ((2.0 * user.level / 5 + 2) * mv.power * atk / def) / 50 + 2;
            bool own = has_type(user.species, mv.type);

            if(own)
            {
                dmg *= 1.5;   // same-type bonus (either of its types)
            }

            double eff = effectiveness(mv.type, target.species);

            if(eff == 0)
            {
                // an immunity: the move does nothing at all
                wait(frames(200));
                line no("It doesn't affect ");
                no.append(battle_name(other));
                no.append("...");
                talk(no);
                hide_line();
                return;
            }

            dmg *= eff;
            int ab = ability_flags(user.species), tab = ability_flags(target.species);

            if((ab & AB_LOW_HP) && own && user.hp <= max_hp(user) / 3.0)
            {
                dmg *= 1.5;
            }

            if((tab & AB_THICK_FUR) && mv.type == T_FIRE)
            {
                dmg *= 0.5;
            }

            if((tab & AB_DAM_BUILDER) && mv.type == T_WATER)
            {
                dmg *= 0.5;
            }

            bool crit = ! (tab & AB_SHELL_ARMOR) && rnd() < 1.0 / 16;

            if(crit)
            {
                dmg *= 1.5;
            }

            int hit = bn::max(1, int(dmg * (0.85 + rnd() * 0.15)));

            // the move's own animation (contact moves lunge in first), then the target takes the hit
            if(fx_data::MOVE_FX[key][0].contact)
            {
                lunge_fx(side);
            }

            move_fx(key, side);
            sound::play(eff > 1 || crit ? sound::fx::SFX_HIT_SUPER : eff < 1 ? sound::fx::SFX_HIT_WEAK : sound::fx::SFX_HIT);
            hit_fx(other);
            int before = target.hp;
            target.hp = int16_t(bn::max(0, target.hp - hit));
            animate_hp(other, before, target.hp);
            wait(frames(250));

            if(crit)
            {
                talk("A critical hit!");
            }

            if(eff > 1)
            {
                talk("It's super effective!");
            }

            if(eff < 1)
            {
                talk("It's not very effective...");
            }

            hide_line();
        }

        int foe_move()
        {
            int usable[4];
            int n = 0;

            for(int i = 0; i < _foe.move_count; ++i)
            {
                if(_foe.pp[i] > 0)
                {
                    usable[n++] = i;
                }
            }

            if(! n)
            {
                return 0;
            }

            if(trainer())
            {
                // trainers don't waste turns on moves that can't hit, and sometimes go for the type advantage
                int works[4], best[4];
                int w = 0, b = 0;

                for(int i = 0; i < n; ++i)
                {
                    const move& mv = MOVE_LIST[_foe.moves[usable[i]]];
                    double eff = effectiveness(mv.type, me().species);

                    if(! mv.power || eff > 0)
                    {
                        works[w++] = usable[i];
                    }

                    if(mv.power && eff > 1)
                    {
                        best[b++] = usable[i];
                    }
                }

                if(b && rnd() < (_rematch ? 70 : coach().smart) / 100.0)   // B.trainer.smart: 0.3, a boss's 0.4, a rematch's 0.7
                {
                    return best[roll(b)];
                }

                if(w)
                {
                    return works[roll(w)];
                }
            }

            return usable[roll(n)];
        }

        // ------------------------------------------------------------ Exp. Points, levels and moves

        // a choice from the moves it knows plus the new one; -1 = gave up on the new one
        int choose_forget(critter& m, int k)
        {
            int cur = 0;
            int rows[5];
            int n = m.move_count + 1;

            for(int i = 0; i < m.move_count; ++i)
            {
                rows[i] = m.moves[i];
            }

            rows[n - 1] = k;
            int first = 0;

            auto render = [&]()
            {
                draw_panel(battle_gfx::PANEL_FULL);
                list_rows(FULL, n, cur, first, 3);
                bn::string<48> title("Which move should ");
                title.append(upper(critter_name(m)));
                title.append(" forget?");
                text_at(_panel_text, FULL.x0 + 6, FULL.y0 + 3, title, BLUE_PALETTE);

                for(int i = first; i < n && i < first + 3; ++i)
                {
                    int y = FULL.y0 + 13 + (i - first) * 9;
                    const move& mv = MOVE_LIST[rows[i]];
                    bn::string<32> name(mv.name);

                    if(i == n - 1)
                    {
                        name.append(" NEW");
                    }

                    text_at(_panel_text, FULL.x0 + 10, y, name);
                    bn::string<16> pp("PP ");
                    pp.append(bn::to_string<4>(i == n - 1 ? mv.pp : m.pp[i]));
                    pp.push_back('/');
                    pp.append(bn::to_string<4>(mv.pp));
                    text_at(_panel_text, FULL.x0 + 104, y, pp);

                    if(i == cur)
                    {
                        cursor_at(FULL.x0 + 10, y);
                    }
                }

                const move& sel = MOVE_LIST[rows[cur]];
                bn::string<24> power;

                if(sel.power)
                {
                    power.append("POW ");
                    power.append(bn::to_string<4>(sel.power));
                }
                else
                {
                    power.append("STATUS");
                }

                // its type's tag, then its power and accuracy on one line under it
                power.append(" ACC ");
                power.append(bn::to_string<4>(sel.acc));
                text_at(_panel_text, FULL.x0 + 152, FULL.y0 + 27, power, BLUE_PALETTE);
                _tag.set_tiles(bn::sprite_items::type_tags.tiles_item(), sel.type);
                _tag.set_position(FULL.x0 + 152 + 32 - 120, FULL.y0 + 13 + 16 - 80);
                _tag.set_visible(true);
            };

            while(true)
            {
                render();

                int pick = -2;
                chooser busy(_choosing);

                while(pick == -2)
                {
                    frame();

                    if(moved(cur, n, false))
                    {
                        render();
                    }
                    else if(input::a_pressed())
                    {
                        pick = cur;
                    }
                    else if(input::b_pressed())
                    {
                        pick = n - 1;
                    }
                }

                clear_panel();
                bool is_new = pick == n - 1;
                line q(is_new ? "Give up on learning " : "Forget ");
                q.append(upper(MOVE_LIST[rows[pick]].name));
                q.push_back('?');

                if(ask(q))
                {
                    return is_new ? -1 : pick;
                }
            }
        }

        void learn_move(critter& m, int k)
        {
            const char* name = critter_name(m);
            const move& mv = MOVE_LIST[k];

            if(m.move_count < 4)
            {
                m.moves[m.move_count] = uint8_t(k);
                m.pp[m.move_count] = mv.pp;
                ++m.move_count;
                line l(name);
                l.append(" learned ");
                l.append(upper(mv.name));
                l.push_back('!');
                talk(l);
                return;
            }

            line a(name);
            a.append(" wants to learn ");
            a.append(upper(mv.name));
            a.append("...");
            line b("But ");
            b.append(name);
            b.append(" already knows 4 moves. Pick one to forget, or give up on ");
            b.append(upper(mv.name));
            b.push_back('.');
            talk(a, b);
            int i = choose_forget(m, k);

            if(i < 0)
            {
                line no(name);
                no.append(" did not learn ");
                no.append(upper(mv.name));
                no.push_back('.');
                talk(no);
                return;
            }

            int drop = m.moves[i];
            m.moves[i] = uint8_t(k);
            m.pp[i] = mv.pp;
            line poof(name);
            poof.append(" forgot ");
            poof.append(upper(MOVE_LIST[drop].name));
            poof.append(" and learned ");
            poof.append(upper(mv.name));
            poof.push_back('!');
            talk("1, 2, and... Poof!", poof);
        }

        bool knows(const critter& m, int k)
        {
            for(int i = 0; i < m.move_count; ++i)
            {
                if(m.moves[i] == k)
                {
                    return true;
                }
            }

            return false;
        }

        // level up as many times as the XP allows; the critter on the field shows its XP bar filling
        void settle_levels(critter& m, bool on_field)
        {
            while(true)
            {
                int hi = xp_for(m.level + 1);

                if(on_field)
                {
                    fill_xp(xp_width(m));
                }

                if(m.xp < hi || m.level >= 100)
                {
                    break;
                }

                int old_max = max_hp(m);
                ++m.level;
                m.hp = int16_t(m.hp + max_hp(m) - old_max);

                if(on_field)
                {
                    refresh_boxes();
                    draw_xp(0);
                }

                line grew(critter_name(m));
                grew.append(" grew to Lv. ");
                grew.append(bn::to_string<4>(m.level));
                grew.push_back('!');
                sound::play(sound::fx::SFX_LEVELUP);
                talk(grew);

                const mon& d = MON_LIST[m.species];

                for(int i = 0; i < d.learn_count; ++i)
                {
                    if(d.learnset[i].level == m.level && ! knows(m, d.learnset[i].move))
                    {
                        learn_move(m, d.learnset[i].move);
                    }
                }
            }
        }

        // every critter that battled this foe (and is still standing) gets the full amount; the rest of the team
        // gets 20% of that for cheering from the sidelines. Catching is worth half (battle.js gainXp)
        void gain_xp(double mult)
        {
            const mon& d = MON_LIST[_foe.species];
            int base = int((d.hp + d.atk + d.def + d.spd) / 3.0 + 0.5);   // Math.round
            int full = bn::max(1, int(double(base) * _foe.level / 7 * (trainer() ? 1.5 : 1) * mult));
            int order[6];
            int n = 0;

            if(me().hp > 0)
            {
                order[n++] = _me;   // the one on the field goes first
            }

            for(int i = 0; i < game.party.size(); ++i)
            {
                if(i != _me && game.party[i].hp > 0 && (_fought & (1 << i)))
                {
                    order[n++] = i;
                }
            }

            for(int k = 0; k < n; ++k)
            {
                critter& m = game.party[order[k]];
                m.xp += full;
                line got(critter_name(m));
                got.append(" gained ");
                got.append(bn::to_string<8>(full));
                got.append(" Exp. Points!");
                talk(got);
                settle_levels(m, order[k] == _me);
            }

            int rest[6];
            int r = 0;

            for(int i = 0; i < game.party.size(); ++i)
            {
                bool fighter = false;

                for(int k = 0; k < n; ++k)
                {
                    fighter |= order[k] == i;
                }

                if(! fighter && game.party[i].hp > 0)
                {
                    rest[r++] = i;
                }
            }

            if(! r)
            {
                return;
            }

            int share = bn::max(1, int(full * 0.2));

            for(int k = 0; k < r; ++k)
            {
                game.party[rest[k]].xp += share;
            }

            line l;

            if(r == 1)
            {
                l.append(critter_name(game.party[rest[0]]));
                l.append(" got ");
                l.append(bn::to_string<8>(share));
                l.append(" Exp. Points for cheering from the sidelines!");
            }
            else
            {
                l.append("The rest of the team got ");
                l.append(bn::to_string<8>(share));
                l.append(" Exp. Points each for cheering from the sidelines!");
            }

            talk(l);

            for(int k = 0; k < r; ++k)
            {
                settle_levels(game.party[rest[k]], false);
            }
        }

        // ------------------------------------------------------------ nets and running

        void net_frames(int ms, double x0, double y0, double a0, double x1, double y1, double a1)
        {
            int n = frames(ms);

            for(int i = 1; i <= n; ++i)
            {
                double t = ease_out(double(i) / n);
                _net_dx = x0 + (x1 - x0) * t;
                _net_dy = y0 + (y1 - y0) * t;
                _net_angle = a0 + (a1 - a0) * t;
                frame();
            }
        }

        // caught! The net glows warm and a burst of little stars pops up over it, twinkling away
        void caught_fx()
        {
            constexpr int STARS = 5;
            constexpr double DX[STARS] = { -26, -14, 0, 14, 26 }, RISE[STARS] = { 16, 28, 34, 28, 16 };
            bn::vector<bn::sprite_ptr, STARS> stars;

            for(int k = 0; k < STARS; ++k)
            {
                if(bn::optional<bn::sprite_ptr> st = bn::sprite_items::catch_star.create_sprite_optional(NET_X - 120, NET_Y - 80, k % 2))
                {
                    st->set_bg_priority(2);
                    st->set_z_order(-2);
                    st->set_visible(false);
                    stars.push_back(bn::move(*st));
                }
            }

            sound::play(sound::fx::SFX_SPARKLE);
            bn::sprite_palette_ptr glow = _net->palette();
            int n = frames(900);

            for(int i = 1; i <= n; ++i)
            {
                double t = double(i) / n;
                double pulse = t < 0.3 ? t / 0.3 : 1 - (t - 0.3) / 0.7;
                glow.set_fade(bn::color(31, 28, 12), bn::fixed(0.6 * pulse));

                for(int k = 0; k < stars.size(); ++k)
                {
                    double u = bn::min(1.0, t * 1.6);
                    double e = 1 - (1 - u) * (1 - u);   // quick out, then settle
                    bn::sprite_ptr& st = stars[k];
                    st.set_visible(t < 0.85 || (i / 3) % 2 == 0);   // they twinkle out at the end
                    st.set_position(int(NET_X + DX[k] * e) - 120, int(NET_Y - 8 - RISE[k] * e) - 80);
                    st.set_tiles(bn::sprite_items::catch_star.tiles_item(), t > 0.7 ? 2 : (k + i / 6) % 2);
                }

                frame();
            }

            glow.set_fade(bn::color(0, 0, 0), 0);
            wait(frames(150));
        }

        bool throw_net(int kind)
        {
            --game.bag[kind];
            line threw("Fletcher threw a ");
            threw.append(upper(ITEM_LIST[kind].name));
            threw.push_back('!');
            sound::play(sound::fx::SFX_NET);
            talk(threw);
            const bn::sprite_item& ball = kind == IT_SUPER_NET ? bn::sprite_items::net_super
                                        : kind == IT_GOLDEN_NET ? bn::sprite_items::net_gold : bn::sprite_items::net;
            const bn::sprite_item& spread = kind == IT_SUPER_NET ? bn::sprite_items::net_open_super
                                          : kind == IT_GOLDEN_NET ? bn::sprite_items::net_open_gold : bn::sprite_items::net_open;

            // the net flies open, spinning, from far down-left up over the foe...
            _net = spread.create_sprite(0, 0);
            _net->set_scale(bn::fixed(1.2));
            _net->set_bg_priority(2);
            _net->set_z_order(-1);
            net_frames(420, -96, 73.6, -360, 0, -40, -20);

            // ...then spreads out and drops over it
            for(int i = 1, n = frames(220); i <= n; ++i)
            {
                double t = ease_out(double(i) / n);
                _net_dy = -40 + 26 * t;
                _net_angle = -20 + 20 * t;
                _net->set_scale(bn::fixed(1.2 + 0.8 * t));   // lands at 2x, the critters' pixel size
                frame();
            }

            wait(frames(120));

            // a white flash: the critter and the net glow, and it all pulls into the round net
            sound::play(sound::fx::SFX_SPARKLE);
            bn::sprite_palette_ptr glow = _net->palette();

            for(int i = 1, n = frames(260); i <= n; ++i)
            {
                double t = double(i) / n;
                _view[FOE].tint = 4;
                _view[FOE].shrink = 1 - 0.85 * t;
                _view[FOE].alpha = 16 - 12 * i / n;
                glow.set_fade(bn::color(31, 31, 31), bn::fixed(bn::min(1.0, t * 1.6)));
                _net->set_scale(bn::fixed(2 - 0.8 * t));
                _net_dy = -14 + 14 * t;
                frame();
            }

            _view[FOE].shown = false;
            _view[FOE].alpha = 16;
            _view[FOE].tint = 0;
            _net = ball.create_sprite(0, 0);
            _net->set_scale(2);
            _net->set_bg_priority(2);
            _net->set_z_order(-1);
            _net_dy = 0;
            _net_angle = 0;
            glow = _net->palette();

            for(int i = 1, n = frames(220); i <= n; ++i)
            {
                glow.set_fade(bn::color(31, 31, 31), bn::fixed(1 - double(i) / n));
                frame();
            }

            glow.set_fade(bn::color(0, 0, 0), 0);
            int max = max_hp(_foe);
            int bonus = ITEM_LIST[kind].net;
            double a = ((3.0 * max - 2 * _foe.hp) * MON_LIST[_foe.species].catch_rate * (bonus >= 255 ? 255 : bonus / 10.0)) / (3.0 * max);
            double p = kind == IT_GOLDEN_NET ? 1 : bn::min(1.0, (a / 255) * 1.3);
#ifdef TEST_SURE_CATCH
            p = 1;   // test builds: every net catches
#endif
            double each = p <= 0 ? 0 : root4(p);   // Math.pow(p, 0.25)
            wait(frames(650));
            int shakes = 0;

            while(shakes < 3 && rnd() < each)
            {
                ++shakes;
                sound::play(sound::fx::SFX_WOBBLE);

                // wobble: rotate -22, then 22, then back
                int n = frames(600);

                for(int i = 1; i <= n; ++i)
                {
                    double t = double(i) / n;
                    _net_angle = t < 0.25 ? -22 * t / 0.25 : t < 0.75 ? -22 + 44 * (t - 0.25) / 0.5 : 22 - 22 * (t - 0.75) / 0.25;
                    frame();
                }

                _net_angle = 0;
                wait(frames(100 + 550));
            }

            bool caught = shakes == 3 && rnd() < each;
            wait(frames(450));

            if(! caught)
            {
                _net.reset();
                _view[FOE].shrink = 1;
                _view[FOE].shown = true;
                constexpr const char* BROKE[4] = { "Oh no! It broke free!", "Aww! It looked like it was caught!",
                                                   "Argh! So close!", "Shoot! It was almost caught!" };
                sound::play(sound::fx::SFX_BREAKOUT);
                talk(BROKE[shakes]);
                return false;
            }

            caught_fx();
            const char* name = critter_name(_foe);
            line got("Gotcha! ");
            got.append(name);
            got.append(" was caught!");
            sound::jingle(audio_info::JINGLE_CATCH);
            _music = audio_info::SONG_VICTORY;   // B.won: the calm victory loop under the rest
            talk(got);
            gain_xp(0.5);
            bool is_new = ! caught_like(_foe);
            mark_caught(_foe.species, _foe.phase);

            if(is_new)
            {
                line guide(name);
                guide.append("'s data was added to the FIELD GUIDE.");
                talk(guide);
            }

            critter mon = _foe;
            mon.grow_wait = 0;

            if(! game.party.full())
            {
                game.party.push_back(mon);
                line joined(name);
                joined.append(" joined your team!");
                talk(joined);
            }
            else
            {
                if(! game.box.full())
                {
                    game.box.push_back(mon);
                }

                line boxed("Your team is full, so ");
                boxed.append(name);
                boxed.append(" went into the CRITTER BOX on your computer.");
                talk(boxed);
            }

            return true;
        }

        bool try_run()
        {
            if(trainer())
            {
                talk(_trainer == trainer_data::DELANEY || _trainer == trainer_data::DELANEY_FINALE
                     ? "No! There's no running from a battle with your sister!" : "No! There's no running from a trainer battle!");
                return false;
            }

            ++_runs;
            double my = stat(ME, SPD), theirs = stat(FOE, SPD);
            bool ok = (ability_flags(me().species) & AB_RUN) || my >= theirs ||
                      rnd() * 256 < (my * 128) / theirs + 30 * _runs;
            if(ok)
            {
                sound::play(sound::fx::SFX_RUN);
            }

            talk(ok ? "Got away safely!" : "Can't escape!");
            return ok;
        }

        // your critter comes in from the left while "Go, X!" shows (battle.js meIn)
        void me_in()
        {
            set_sprite(ME);
            _view[ME].shown = true;
            show_box(ME, true);
            line go("Go, ");
            go.append(critter_name(me()));
            go.push_back('!');
            sound::play(sound::fx::SFX_SENDOUT);
            int hold = show_line(go);
            int n = frames(420);
            slide(ME, -136, 0, 420, false);

            if(hold > n)
            {
                wait(hold - n);
            }

            hide_line();
        }

        void recall()
        {
            line back("Come back, ");
            back.append(critter_name(me()));
            back.push_back('!');
            talk(back);
            sound::play(sound::fx::SFX_RECALL);
            slide(ME, 0, -136, 340, true);
            _view[ME].shown = false;
            wait(frames(20));
        }

        void send_out(int slot)
        {
            _me = slot;
            _fought |= 1 << slot;
            _stages[ME][ATK] = _stages[ME][DEF] = _stages[ME][SPD] = 0;
            me_in();
        }

        bool any_standing()
        {
            for(const critter& m : game.party)
            {
                if(m.hp > 0)
                {
                    return true;
                }
            }

            return false;
        }

        // true if the battle ended
        bool check_faints()
        {
            if(_foe.hp <= 0)
            {
                empty_bar(FOE);
                sound::play(sound::fx::SFX_FAINT);
                faint_fx(FOE);
                _foes[_foe_at] = _foe;
                int next = -1;

                for(int i = 0; i < _foe_count && next < 0; ++i)
                {
                    if(_foes[i].hp > 0)
                    {
                        next = i;
                    }
                }

                if(next < 0)
                {
                    _music = audio_info::SONG_VICTORY;   // the victory tune, then its calm loop
                    sound::jingle(audio_info::JINGLE_WIN);
                }

                line f = cap(battle_name(FOE));
                f.append(" fainted!");
                talk(f);
                gain_xp(1);

                if(next < 0)
                {
                    _result = RESULT_WIN;
                    return true;
                }

                // the trainer comes back with a remark and names the next critter
                draw_balls();
                show_box(FOE, false);
                int sent = 0;

                for(int i = 0; i < _foe_count; ++i)
                {
                    sent += _foes[i].hp <= 0;
                }

                constexpr const char* NEXT_REMARKS[4] = { "Not bad! But I've got more.", "Okay, okay. Time to get serious!",
                                                          "Whoa. You're pretty good!", "Hmm. Let's try this one!" };
                bn::string<24> nm = upper(critter_name(_foes[next]));
                line up("Next up is ");
                up.append(nm);
                up.push_back('!');
                show_trainer();
                const trainer_data::trainer& t = coach();
                talk(sent - 1 < t.next_count ? t.next[sent - 1] : NEXT_REMARKS[(sent - 1) % 4], up);

                bool others = false;

                for(int i = 0; i < game.party.size(); ++i)
                {
                    others |= i != _me && game.party[i].hp > 0;
                }

                if(me().hp > 0 && others)
                {
                    line q(coach().name);
                    q.append(" is about to send out ");
                    q.append(nm);
                    q.append(". Will Fletcher change critters?");

                    if(ask(q))
                    {
                        // chooseSwap: picking the one that's out keeps it
                        int idx = choose_team("Switch critters?", false, PICK_KEEP);
                        clear_panel();

                        if(idx >= 0 && idx != _me && game.party[idx].hp > 0)
                        {
                            recall();
                            send_out(idx);
                        }
                    }
                }

                hide_trainer();
                _foe_at = next;
                _foe = _foes[next];
                line sent_out(coach().name);
                sent_out.append(" sent out ");
                sent_out.append(nm);
                sent_out.push_back('!');
                talk(sent_out);
                foe_in();
                return false;
            }

            if(me().hp <= 0)
            {
                empty_bar(ME);
                sound::play(sound::fx::SFX_FAINT);
                faint_fx(ME);
                show_box(ME, false);
                line f(critter_name(me()));
                f.append(" fainted!");
                talk(f);

                if(! any_standing())
                {
                    _result = RESULT_LOSE;
                    return true;
                }

                int next = choose_team("Choose who goes next.", true, PICK_SWITCH);
                clear_panel();
                send_out(next);
            }

            return false;
        }

        // ------------------------------------------------------------ growing up

        void grow_up(critter& m, int target)
        {
            const char* name = critter_name(m);
            clear_panel();
            show_box(ME, false);
            show_box(FOE, false);
            _view[ME].sprite.reset();
            _view[FOE].sprite.reset();
            _net.reset();
            _caught_icon.reset();
            _trainer_sprite.reset();   // after a trainer win: the stage shows only the critter
            _balls.clear();
            _ball_out_palette.reset();

            critter next = m;
            next.phase = uint8_t(target);
            // .grow: a dark blue stage; the critter at left 33%, top 6% (center 120, 50)
            _back->set_visible(false);
            bn::bg_palettes::set_transparent_color(bn::color(0x1a >> 3, 0x24 >> 3, 0x48 >> 3));
            bn::sprite_ptr old_look = mon_art::FRONT[art_of(m)]->create_sprite(0, 50 - 80);
            bn::sprite_ptr new_look = mon_art::FRONT[art_of(next)]->create_sprite(0, 50 - 80);
            old_look.set_scale(2);
            new_look.set_scale(2);
            new_look.set_visible(false);
            line what("What? ");
            what.append(name);
            what.append(" is growing up!");
            talk(what);

            text_sprites hint;
            text_at(hint, 233 - _text.width("Hold B to stop"), 5, "Hold B to stop", HINT_PALETTE);
            // the shapes go white
            bn::sprite_palette_ptr old_pal = old_look.palette();
            bn::sprite_palette_ptr new_pal = new_look.palette();
            old_pal.set_fade(bn::color(31, 31, 31), 1);
            new_pal.set_fade(bn::color(31, 31, 31), 1);
            bool stopped = false;

            for(int i = 0; i < 18 && ! stopped; ++i)
            {
                // the old and new shapes trade places faster and faster
                old_look.set_visible(i % 2 == 0);
                new_look.set_visible(i % 2 == 1);
                int n = frames(bn::max(55, 380 - i * 20));

                for(int f = 0; f < n; ++f)
                {
                    frame();

                    if(input::b_held())
                    {
                        stopped = true;
                        break;
                    }
                }
            }

            hint.clear();

            if(stopped)
            {
                old_look.set_visible(true);
                new_look.set_visible(false);
                old_pal.set_fade(bn::color(31, 31, 31), 0);
                m.grow_wait = m.level;
                line huh("Huh? ");
                huh.append(name);
                huh.append(" stopped growing up.");
                talk(huh);
                return;
            }

            old_look.set_visible(false);
            new_look.set_visible(true);

            // .grow.flash: the whole screen flashes white
            for(int i = 0, n = frames(420); i <= n; ++i)
            {
                bn::fixed k = bn::fixed(1) - bn::fixed(i) / n;
                bn::bg_palettes::set_fade(bn::color(31, 31, 31), k);
                bn::sprite_palettes::set_fade(bn::color(31, 31, 31), k);
                frame();
            }

            bn::bg_palettes::set_fade(bn::color(31, 31, 31), 0);
            bn::sprite_palettes::set_fade(bn::color(31, 31, 31), 0);
            new_pal.set_fade(bn::color(31, 31, 31), 0);
            wait(frames(250));
            int old_max = max_hp(m);
            m.phase = uint8_t(target);
            m.grow_wait = 0;
            m.hp = int16_t(bn::max(1, m.hp + max_hp(m) - old_max));
            mark_caught(m.species, m.phase);
            const mon& d = MON_LIST[m.species];
            int label = d.phase_label[target];
            line congrats("Congratulations! ");
            congrats.append(name);
            congrats.append(label == 2 ? " grew into an " : " grew into a ");
            congrats.append(label == 0 ? "YOUNG" : label == 1 ? "TEEN" : "ADULT");
            congrats.push_back('!');
            talk(congrats);

            if(d.phase_move[target] != NONE && ! knows(m, d.phase_move[target]))
            {
                learn_move(m, d.phase_move[target]);
            }

            bn::bg_palettes::set_transparent_color(bn::color(0, 0, 0));
        }

        void run_growth()
        {
            for(critter& m : game.party)
            {
                int target = phase_for(m.species, m.level);

                if(target > m.phase && m.grow_wait != m.level)
                {
                    grow_up(m, target);   // held B: wait for the next level
                }
            }
        }

    public:
        int fight_it_out();
        void fight_wild_intro();
        void fight_turns();
        int wrap_up();

        // the trainer's own lines: with their face over the box, or "Name: " in front when they have none
        void trainer_says(const char* const* lines, int count)
        {
            int face = faces::of(coach().id);

            if(face >= 0)
            {
                _talk.set_speaker(face);
                say_lines(lines, count);
                return;
            }

            line said[4];
            bn::string_view v[4];
            int n = bn::min(count, 4);

            for(int i = 0; i < n; ++i)
            {
                said[i] = coach().name;
                said[i].append(": ");
                said[i].append(bn::string_view(lines[i]).substr(0, bn::min(bn::string_view(lines[i]).size(), 100)));
                v[i] = said[i];
            }

            talk(v, n);
        }

        void say_lines(const char* const* lines, int count)
        {
            bn::string_view v[8];

            for(int i = 0; i < count && i < 8; ++i)
            {
                v[i] = lines[i];
            }

            talk(v, bn::min(count, 8));
        }
    };

    int fight::fight_it_out()
    {
        mark_seen(_foe.species, _foe.phase);

        if(trainer())
        {
            // the trainer opens with their battle sprite, then sends out their first critter
            wait(frames(500));
            draw_balls();
            show_trainer();
            line wants = full_name();
            wants.append(" wants to battle!");
            talk(wants);
            hide_trainer();
            foe_in();
            line sent_out(coach().name);
            sent_out.append(" sent out ");
            sent_out.append(upper(critter_name(_foe)));
            sent_out.push_back('!');
            talk(sent_out);
        }
        else
        {
            fight_wild_intro();
        }

        me_in();
        fight_turns();
        return wrap_up();
    }

    void fight::fight_wild_intro()
    {
        // the foe slides in from the right with its box up
        set_sprite(FOE);
        _view[FOE].shown = true;
        show_box(FOE, true);
        slide(FOE, 136, 0, 450, false);
        wait(frames(50));

        line appeared;

        if(MON_LIST[_foe.species].mythical)
        {
            appeared.append("The mystery critter is... ");
        }
        else
        {
            appeared.append("A wild ");
        }

        appeared.append(upper(critter_name(_foe)));
        appeared.append(MON_LIST[_foe.species].mythical ? "!" : " appeared!");
        talk(appeared);
    }

    void fight::fight_turns()
    {
        while(_result < 0)
        {
            action act = choose_action();
            bool mine = false;

            if(act.type == DO_RUN)
            {
                if(try_run())
                {
                    _result = RESULT_RUN;
                    break;
                }
            }
            else if(act.type == DO_ITEM)
            {
                if(ITEM_LIST[act.arg].net)
                {
                    if(throw_net(act.arg))
                    {
                        _result = RESULT_CAUGHT;
                        break;
                    }
                }
                else
                {
                    // a healing item on the critter picked (the one out, or one on the bench)
                    critter& m = game.party[act.target];
                    const item& it = ITEM_LIST[act.arg];
                    int max = max_hp(m);
                    int healed = bn::min(int(it.heal), max - m.hp);
                    --game.bag[act.arg];
                    line used;

                    if(act.arg == IT_TREAT)
                    {
                        used.append("Fletcher gave ");
                        used.append(critter_name(m));
                        used.append(" a CRITTER TREAT. Crunch crunch!");
                    }
                    else
                    {
                        used.append("Fletcher used a ");
                        used.append(upper(it.name));
                        used.append(" on ");
                        used.append(critter_name(m));
                        used.push_back('.');
                    }

                    talk(used);
                    m.hp = int16_t(m.hp + healed);

                    if(healed)
                    {
                        sound::play(sound::fx::SFX_HEAL);
                    }

                    if(act.target == _me)
                    {
                        animate_hp(ME, m.hp - healed, m.hp);
                    }

                    wait(frames(200));
                    line said;

                    if(healed)
                    {
                        said.append(critter_name(m));
                        said.append("'s HP was restored by ");
                        said.append(bn::to_string<4>(healed));
                        said.push_back('.');
                    }
                    else
                    {
                        said.append("It had no effect...");
                    }

                    talk(said);
                }
            }
            else if(act.type == DO_SWITCH)
            {
                recall();
                send_out(act.arg);
            }
            else
            {
                mine = true;
            }

            // order: Speed decides, ties are a coin flip
            int foe_slot = foe_move();
            double my_spd = stat(ME, SPD), foe_spd = stat(FOE, SPD);
            bool me_first = mine && (my_spd > foe_spd || (my_spd == foe_spd && rnd() < 0.5));
            int order[2] = { me_first ? ME : FOE, me_first ? FOE : ME };
            int count = mine ? 2 : 1;

            if(! mine)
            {
                order[0] = FOE;
            }

            int me_slot = _me;
            int foe_at = _foe_at;

            for(int i = 0; i < count; ++i)
            {
                int side = order[i];

                if(side == ME && (_me != me_slot || me().hp <= 0))
                {
                    continue;
                }

                if(side == FOE && (_foe_at != foe_at || _foe.hp <= 0))
                {
                    continue;
                }

                use_move(side, side == ME ? act.arg : foe_slot);

                if(check_faints())
                {
                    break;
                }
            }
        }

    }

    int fight::wrap_up()
    {
        if(_result == RESULT_WIN && trainer())
        {
            // the prize: theirs, or 25 for each level of their strongest critter
            int top = 0;

            for(int i = 0; i < _foe_count; ++i)
            {
                top = bn::max(top, int(_foes[i].level));
            }

            int prize = coach().prize ? coach().prize : 25 * top;

            if(_rematch)
            {
                prize *= 2;   // startBossBattle: b.prize * 2
            }
            game.money += prize;
            show_trainer();
            line beat("Fletcher defeated ");
            beat.append(full_name());
            beat.push_back('!');
            talk(beat);
            trainer_says(coach().lose, coach().lose_count);
            line got("Fletcher got $");
            got.append(bn::to_string<8>(prize));
            got.append(" for winning!");
            talk(got);
        }

        if(_result == RESULT_WIN && ! trainer() && (ability_flags(me().species) & AB_STASH) && rnd() < 0.3)
        {
            ++game.bag[IT_POTION];
            line found(critter_name(me()));
            found.append(" found a POTION it had stashed away!");
            talk(found);
        }

        if(_result == RESULT_LOSE)
        {
            _music = sound::NO_SONG;
            sound::jingle(audio_info::JINGLE_LOSE);
            talk("Fletcher is out of critters that can battle!");

            if(trainer())
            {
                // the trainer's closing line
                show_trainer();
                trainer_says(coach().win, coach().win_count);
            }

            talk("Fletcher hurried home...");
        }

        if(_result == RESULT_WIN || _result == RESULT_CAUGHT)
        {
            run_growth();
        }

        clear_panel();
        return _result;
    }

    int fight::run()
    {
        return fight_it_out();
    }

    void fight::candy(int slot, int levels, const char* candy_name)
    {
        critter& m = game.party[slot];
        const char* name = critter_name(m);
        _back->set_visible(false);
        bn::bg_palettes::set_transparent_color(bn::color(0x1a >> 3, 0x24 >> 3, 0x48 >> 3));   // the grow stage
        bn::optional<bn::sprite_ptr> look = mon_art::FRONT[art_of(m)]->create_sprite(0, 50 - 80);
        look->set_scale(2);
        line ate(name);
        ate.append(" ate the ");
        ate.append(upper(candy_name));
        ate.append(". Yum!");
        talk(ate);
        int to = bn::min(100, m.level + levels);

        while(m.level < to)
        {
            int old_max = max_hp(m);
            ++m.level;
            m.xp = bn::max(int(m.xp), xp_for(m.level));
            m.hp = int16_t(bn::max(1, m.hp + max_hp(m) - old_max));
            line grew(name);
            grew.append(" grew to Lv. ");
            grew.append(bn::to_string<4>(m.level));
            grew.push_back('!');
            sound::play(sound::fx::SFX_LEVELUP);
            talk(grew);
            const mon& d = MON_LIST[m.species];

            for(int i = 0; i < d.learn_count; ++i)
            {
                if(d.learnset[i].level == m.level && ! knows(m, d.learnset[i].move))
                {
                    learn_move(m, d.learnset[i].move);
                }
            }
        }

        int target = phase_for(m.species, m.level);

        if(target > m.phase && m.grow_wait != m.level)
        {
            look.reset();
            grow_up(m, target);
        }

        clear_panel();
        bn::bg_palettes::set_transparent_color(bn::color(0, 0, 0));
    }
}

void run_candy(dialog& talk, int slot, int levels, const char* candy_name)
{
    alignas(fight) static BN_DATA_EWRAM_BSS uint8_t storage[sizeof(fight)];
    battle_setup setup;
    setup.foe = game.party[slot];
    fight* f = new(storage) fight(talk, setup);
    f->candy(slot, levels, candy_name);
    f->~fight();
    bn::core::update();   // the stage's memory comes back before the menu draws again
}

int run_battle(dialog& talk, const battle_setup& setup)
{
    // in EWRAM: the stack (in IWRAM) is already deep under main()
    alignas(fight) static BN_DATA_EWRAM_BSS uint8_t storage[sizeof(fight)];
    fight* f = new(storage) fight(talk, setup);
    int result = f->run();
    f->~fight();
    bn::blending::set_transparency_alpha(1);
    bn::bg_palettes::set_transparent_color(bn::color(0, 0, 0));   // a grow-up stopped with B leaves the stage's navy
    return result;
}
