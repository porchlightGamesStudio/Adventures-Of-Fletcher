#include "sign.h"

#include "bn_bg_palette_item.h"
#include "bn_color.h"
#include "bn_regular_bg_map_cell.h"
#include "bn_size.h"
#include "bn_span.h"
#include "bn_sprite_palette_item.h"
#include "bn_sprite_text_generator.h"
#include "bn_string.h"
#include "bn_tile.h"

#include "fonts.h"
#include "menu_gfx.h"
#include "menu_tiles_bin.h"
#include "bn_regular_bg_items_dialog_box.h"

namespace
{
    // .sign: in 5 steps over 250 ms, 2.2 s on screen
    constexpr int SLIDE = 15, SHOW = 132;
    constexpr int LEFT = 10;          // left: 4%
    constexpr int MAX_TEXT = 216;     // wider than that: two lines

    constexpr bn::color INK_COLOR(5, 5, 6);   // --banner-ink #2a2a33
    constexpr bn::color SHADE_COLOR(0xd8 >> 3, 0xd2 >> 3, 0xc4 >> 3);   // fonts.h: the drop shadow (color 12)
    constexpr bn::color CREAM_COLOR(0xf8 >> 3, 0xf4 >> 3, 0xe8 >> 3);   // color 0: as the dialog's, so they share a palette
    constexpr bn::color INK_COLORS[16] = { CREAM_COLOR, INK_COLOR, INK_COLOR, INK_COLOR, INK_COLOR, INK_COLOR, INK_COLOR,
                                           INK_COLOR, INK_COLOR, INK_COLOR, INK_COLOR, INK_COLOR, SHADE_COLOR, INK_COLOR,
                                           INK_COLOR, INK_COLOR };
    constexpr bn::sprite_palette_item INK(INK_COLORS, bn::bpp_mode::BPP_4);
}

void sign_banner::show(const bn::string_view& text)
{
    hide();
    bn::sprite_text_generator gen(fonts::FONT_NORMAL);
    gen.set_left_alignment();
    gen.set_bg_priority(0);
    gen.set_palette_item(INK);

    // one line, or two split at a space near the middle
    bn::string_view lines[2] = { text, bn::string_view() };
    int count = 1;

    if(gen.width(text) > MAX_TEXT)
    {
        int mid = text.size() / 2, cut = -1;

        for(int d = 0; d < mid && cut < 0; ++d)
        {
            if(text[mid + d] == ' ')
            {
                cut = mid + d;
            }
            else if(text[mid - d] == ' ')
            {
                cut = mid - d;
            }
        }

        if(cut > 0)
        {
            lines[0] = text.substr(0, cut);
            lines[1] = text.substr(cut + 1);
            count = 2;
        }
    }

    int width = 0;

    for(int i = 0; i < count; ++i)
    {
        width = bn::max(width, gen.width(lines[i]));
    }

    int cols = bn::min(29, (width + 15) / 8 + 1);   // padding .9em each side, the border
    int rows = count * 2 + 1;                         // text rows, then the bottom border (the top one is off screen)
    _height = rows * 8;
    _right = LEFT + cols * 8;

    // the world takes nearly every background color: share the dialog box's palette (cream, the edge blue)
    bn::bg_palette_ptr palette = bn::regular_bg_items::dialog_box.palette_item().create_palette();
    bn::regular_bg_tiles_ptr tiles = bn::regular_bg_tiles_ptr::allocate(menu_gfx::TILES, bn::bpp_mode::BPP_4);
    bn::regular_bg_map_ptr map = bn::regular_bg_map_ptr::allocate(bn::size(32, 32), tiles, palette);
    const bn::tile* source = reinterpret_cast<const bn::tile*>(menu_tiles_bin);
    bn::tile* vram = tiles.vram()->data();

    for(int i = 0; i < menu_gfx::TILES; ++i)
    {
        // the menu's bank 0 has the edge at 1 and cream at 2; the dialog box's palette has them the other way round
        bn::tile t = source[i];

        for(uint32_t& row : t.data)
        {
            uint32_t out = 0;

            for(int k = 0; k < 8; ++k)
            {
                uint32_t c = (row >> (k * 4)) & 15;
                c = c == 1 ? 2 : c == 2 ? 1 : c;
                out |= c << (k * 4);
            }

            row = out;
        }

        vram[i] = t;
    }

    bn::regular_bg_map_cell* cells = map.vram()->data();
    int offset = map.tiles_offset(), bank = map.palette_banks_offset();

    for(int i = 0; i < 32 * 32; ++i)
    {
        cells[i] = bn::regular_bg_map_cell(menu_gfx::BLANK + offset);
    }

    // map row 0 is the box's top border (above the screen once it's down)
    for(int y = 0; y <= rows; ++y)
    {
        int row = y == 0 ? 0 : y == rows ? 2 : 1;

        for(int x = 0; x < cols; ++x)
        {
            int col = x == 0 ? 0 : x == cols - 1 ? 2 : 1;
            int tile = menu_gfx::OVER_TL + row * 3 + col;
            cells[y * 32 + x] = bn::regular_bg_map_cell((tile + offset) | (bank << 12));
        }
    }

    bn::regular_bg_ptr bg = bn::regular_bg_ptr::create(0, 0, map);
    bg.set_priority(0);
    _parts.emplace(parts{ bn::move(palette), bn::move(tiles), bn::move(map), bn::move(bg), {}, {} });

    for(int i = 0; i < count; ++i)
    {
        int before = _parts->text.size();
        gen.generate(LEFT + 8 + (cols * 8 - 16 - gen.width(lines[i])) / 2 - 120, 0, lines[i], _parts->text);

        for(int k = before; k < _parts->text.size(); ++k)
        {
            _parts->text_y.push_back(8 + i * 16);   // the line's top, in box pixels (row 0 is the hidden border)
        }
    }

    for(bn::sprite_ptr& s : _parts->text)
    {
        s.set_z_order(-20);
    }

    _clock = 0;
    _place(0);
}

void sign_banner::_place(int drop)
{
    // drop: how far down it has slid, 0 to _height
    int top = drop - _height - 8;   // the box's map row 0 in screen pixels
    // a 32x32 map is 256x256 px: map pixel (0, 0) at screen (x, y) means a position of (x + 8, y + 48)
    _parts->bg.set_position(LEFT + 8, top + 48);

    for(int i = 0; i < _parts->text.size(); ++i)
    {
        // the 8x16 font's sprites are centered: their top is 8 px above their position
        _parts->text[i].set_y(top + _parts->text_y[i] + 8 - 80);
    }
}

void sign_banner::update()
{
    if(! _parts)
    {
        return;
    }

    ++_clock;
    int t = _clock < SLIDE ? _clock : _clock < SLIDE + SHOW ? SLIDE : SLIDE * 2 + SHOW - _clock;

    if(t <= 0)
    {
        hide();
        return;
    }

    _place(_height * (t / 3 * 3) / SLIDE);   // steps(5)
}

void sign_banner::hide()
{
    _parts.reset();
}
