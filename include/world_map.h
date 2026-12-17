#pragma once

// Streams the whole neighborhood (283x356 map tiles, two layers) through two 32x32 hardware maps
// and a cache of 1024 VRAM tiles. Only the cells on screen are loaded; tiles are reference counted
// and a tile slot is reused one frame after its last cell leaves the screen.

#include "bn_regular_bg_ptr.h"
#include "bn_regular_bg_map_ptr.h"
#include "bn_regular_bg_tiles_ptr.h"
#include "bn_bg_palette_ptr.h"
#include "bn_color.h"
#include "bn_fixed.h"
#include "bn_tile.h"
#include "bn_regular_bg_map_cell.h"
#include "bn_vector.h"

class world_map
{

public:
    world_map();

    // Scroll so world pixel (x, y) is at the top-left corner of the screen. Call once per frame.
    void set_view(int x, int y);

    // the dusk and night wash (see people.h set_shade)
    void set_shade(bn::color color, bn::fixed intensity)
    {
        if(_palette.fade_intensity() != intensity || _palette.fade_color() != color)
        {
            _palette.set_fade(color, intensity);
        }
    }

    [[nodiscard]] bool blocked(int tx, int ty) const;

    // A map tile that shows another "below" stack than the map's own, and is solid or not (a soccer ball picked up,
    // or one the critters kicked away), or another "above" stack (layer 1: Conrad's lantern lit; solid is ignored).
    // Redraws it if it's on screen.
    void set_override(int tx, int ty, int stack, bool solid, int layer = 0);
    void clear_override(int tx, int ty);

    // The shade under the trees (night_lights::forest) fades the map's layers too.
    void set_blending(bool on)
    {
        if(on != _blending)
        {
            _blending = on;
            _below.set_blending_enabled(on);
            _above.set_blending_enabled(on);
        }
    }

    // Debug: assert every on-screen cell shows the tile the ROM data says it should (AUTOTOUR builds).
    void check() const;

    [[nodiscard]] int cache_misses() const
    {
        return _overflows;
    }

private:
    bn::bg_palette_ptr _palette;
    bn::regular_bg_tiles_ptr _tiles;
    bn::regular_bg_map_ptr _below_map;
    bn::regular_bg_map_ptr _above_map;
    bn::regular_bg_ptr _below;
    bn::regular_bg_ptr _above;

    // VRAM pointers and Butano's offsets, looked up once (Butano's lookups are too slow to repeat per cell)
    bn::tile* _vram_tiles = nullptr;
    bn::regular_bg_map_cell* _vram_cells[2] = {};
    int _tiles_offset[2] = {};
    int _bank_offset[2] = {};

    struct override_cell
    {
        int16_t x, y;
        uint16_t stack;
        bool solid;
        uint8_t layer;
    };

    bn::vector<override_cell, 24> _overrides;
    bool _loaded = false;
    bool _blending = false;
    int _x0 = 0, _y0 = 0, _x1 = -1, _y1 = -1;   // loaded cell rectangle (8x8 cells, inclusive)
    int _overflows = 0;

    [[nodiscard]] unsigned _entry(int layer, int cx, int cy) const;
    void _load_cell(int cx, int cy);
    void _redraw(int tx, int ty);
    void _unload_cell(int cx, int cy);
    [[nodiscard]] int _acquire(unsigned entry);
    void _release(int slot);
    void _recycle_pending();
};
