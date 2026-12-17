#include "room_view.h"

#include "bn_bg_palette_item.h"
#include "bn_regular_bg_map_cell.h"
#include "bn_size.h"
#include "bn_span.h"
#include "bn_tile.h"

#include "room_tiles_bin.h"
#include "room_data_bin.h"

namespace
{
    constexpr int RING = 32;

    const uint16_t* room_words(int room)
    {
        return reinterpret_cast<const uint16_t*>(room_data_bin + room_info::ROOMS[room].offset);
    }

    bn::bg_palette_ptr make_palette()
    {
        return bn::bg_palette_ptr::create(bn::bg_palette_item(bn::span<const bn::color>(room_info::PALETTE),
                                                              bn::bpp_mode::BPP_4));
    }
}

room_view::room_view(int room) :
    _room(room),
    _info(nullptr),
    _palette(make_palette()),
    _tiles(bn::regular_bg_tiles_ptr::allocate(room_info::ROOMS[room].tiles, bn::bpp_mode::BPP_4)),
    _below_map(bn::regular_bg_map_ptr::allocate(bn::size(RING, RING), _tiles, _palette)),
    _tops_map(bn::regular_bg_map_ptr::allocate(bn::size(RING, RING), _tiles, _palette)),
    _below(bn::regular_bg_ptr::create(0, 0, _below_map)),
    _tops(bn::regular_bg_ptr::create(0, 0, _tops_map))
{
    const uint16_t* words = room_words(room);
    int count = words[0];
    const uint16_t* ids = words + 1;
    const uint16_t* cells[2] = { ids + count, ids + count + room_info::SCREEN_W * room_info::SCREEN_H };
    _info = cells[1] + room_info::SCREEN_W * room_info::SCREEN_H;

    const bn::tile* source = reinterpret_cast<const bn::tile*>(room_tiles_bin);
    bn::tile* vram_tiles = _tiles.vram()->data();

    for(int i = 0; i < count; ++i)
    {
        vram_tiles[i] = source[ids[i]];
    }

    bn::regular_bg_map_ptr* maps[2] = { &_below_map, &_tops_map };

    for(int layer = 0; layer < 2; ++layer)
    {
        bn::regular_bg_map_cell* vram = maps[layer]->vram()->data();
        // Butano may place our tiles and palette banks anywhere: add its offsets to the exported cells
        int tiles_offset = maps[layer]->tiles_offset();
        int banks_offset = maps[layer]->palette_banks_offset();

        // empty cells use the room's own blank tile (slot 0): tile 0 of the char block may belong to another
        // background (the dialog box, or the title's) when Butano puts our tiles further along
        for(int i = 0; i < RING * RING; ++i)
        {
            vram[i] = bn::regular_bg_map_cell(tiles_offset);
        }

        for(int cy = 0; cy < room_info::SCREEN_H; ++cy)
        {
            for(int cx = 0; cx < room_info::SCREEN_W; ++cx)
            {
                unsigned v = cells[layer][cy * room_info::SCREEN_W + cx];
                unsigned slot = v & 0x3FF;

                if(slot)
                {
                    vram[cy * RING + cx] = bn::regular_bg_map_cell(
                                (slot + tiles_offset) | (v & 0x0C00) | (((v >> 12) + banks_offset) << 12));
                }
            }
        }
    }

    // map pixel (0, 0) at the screen's top-left (see world_map::set_view)
    _below.set_position(8, 48);
    _tops.set_position(8, 48);
    _below.set_priority(3);
    _tops.set_priority(2);   // over the walkers behind furniture (bg priority 3), under the rest (2): see behind()
}

int room_view::_tile_info(int tx, int ty) const
{
    const room_info::room& r = info();

    if(tx < 0 || ty < 0 || tx >= r.w || ty >= r.h)
    {
        return 0;
    }

    return _info[ty * r.w + tx];
}

const room_info::warp* room_view::warp_at(int tx, int ty) const
{
    for(const room_info::warp& w : room_info::WARPS)
    {
        if(w.room == _room && w.x == tx && w.y == ty)
        {
            return &w;
        }
    }

    return nullptr;
}

bool room_view::blocked(int tx, int ty, int dir) const
{
    const room_info::room& r = info();

    if(tx < 0 || ty < 0 || tx >= r.w || ty >= r.h)
    {
        return true;
    }

    if(const room_info::warp* w = warp_at(tx, ty))
    {
        return dir != w->from;
    }

    if(ty < 3)
    {
        return true;   // the wall
    }

    int v = _tile_info(tx, ty);
    return (v & room_info::INFO_KIND) && ! (v & room_info::INFO_WALK);
}

bool room_view::on_mat(int tx, int ty) const
{
    const room_info::room& r = info();
    return r.mat_x >= 0 && ty == r.mat_y && (tx == r.mat_x || tx == r.mat_x + 1);
}

int room_view::kind_at(int tx, int ty) const
{
    return _tile_info(tx, ty) & room_info::INFO_KIND;
}

bool room_view::behind(int px, int py) const
{
    // the tiles the walker overlaps (floor and ceil of his position), like updateTops()'s mark()
    int x0 = px >> 4, y0 = py >> 4;
    // (and the row just below: a walker's sprite, a pet's most of all, hangs a few pixels past its tile, into the
    // upper rows of a piece standing right in front of it)
    int x1 = (px + 15) >> 4, y1 = (py + 19) >> 4;
    bool over = false;

    for(int ty = y0; ty <= y1; ++ty)
    {
        for(int tx = x0; tx <= x1; ++tx)
        {
            over |= (_tile_info(tx, ty) & room_info::INFO_TOP) != 0;
        }
    }

    return over;
}
