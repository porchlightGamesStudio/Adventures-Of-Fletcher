#pragma once

// A house interior (the web game's Room scene): one screen, two backgrounds. "below" is the floor, walls and
// furniture; "tops" repeats the upper rows of furniture so they can be drawn over Fletcher while he stands
// behind a piece (Room.updateTops). Data comes from tools/export_rooms.py.

#include "bn_regular_bg_ptr.h"
#include "bn_regular_bg_map_ptr.h"
#include "bn_regular_bg_tiles_ptr.h"
#include "bn_bg_palette_ptr.h"

#include "room_info.h"

class room_view
{

public:
    explicit room_view(int room);

    [[nodiscard]] int index() const
    {
        return _room;
    }

    [[nodiscard]] const room_info::room& info() const
    {
        return room_info::ROOMS[_room];
    }

    // Like Room.blocked(): walls, furniture bottoms, and stairs except from their open end (dir: 0 down, 1 up, 2 left, 3 right).
    [[nodiscard]] bool blocked(int tx, int ty, int dir) const;

    // Stairs at (tx, ty), or nullptr.
    [[nodiscard]] const room_info::warp* warp_at(int tx, int ty) const;

    [[nodiscard]] bool on_mat(int tx, int ty) const;

    // Piece kind at a tile (0 = nothing), for examining.
    [[nodiscard]] int kind_at(int tx, int ty) const;

    // Screen pixel of the room's top-left corner.
    [[nodiscard]] int left() const
    {
        return info().cell_x * 8;
    }

    [[nodiscard]] int top() const
    {
        return info().cell_y * 8;
    }

    // px, py: a walker's position in room pixels (top-left of the 16x16 tile it is on or between). True while it
    // stands behind a piece of furniture: the tiles it overlaps hold that piece's upper rows (updateTops()'s
    // mark()). The tops layer sits at bg priority 2; a walker behind something is drawn at 3, under it, and
    // everyone else at 2, over it (each walker on its own: Mom behind the table, Dad behind the TV).
    [[nodiscard]] bool behind(int px, int py) const;

private:
    int _room;
    const uint16_t* _info;
    bn::bg_palette_ptr _palette;
    bn::regular_bg_tiles_ptr _tiles;
    bn::regular_bg_map_ptr _below_map;
    bn::regular_bg_map_ptr _tops_map;
    bn::regular_bg_ptr _below;
    bn::regular_bg_ptr _tops;

    [[nodiscard]] int _tile_info(int tx, int ty) const;
};
