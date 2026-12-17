#include "world_map.h"

#include "bn_bg_palette_item.h"
#include "bn_regular_bg_map_cell_info.h"
#include "bn_span.h"
#include "bn_tile.h"
#include "bn_memory.h"
#include "bn_size.h"
#include "bn_log.h"
#include "bn_assert.h"

#include "world_info.h"
#include "world_tiles_bin.h"
#include "world_below_stacks_bin.h"
#include "world_above_stacks_bin.h"
#include "world_below_map_bin.h"
#include "world_above_map_bin.h"
#include "world_collision_bin.h"

#define EWRAM_BSS __attribute__((section(".sbss")))

namespace
{
    constexpr int SLOTS = 1024;            // 4bpp tiles in the VRAM cache (2 charblocks)
    constexpr int RING = 32;               // hardware map is 32x32 cells and wraps
    constexpr unsigned NO_SLOT = 0xFFFF;

    // world tile id -> VRAM slot (NO_SLOT when not loaded)
    EWRAM_BSS uint16_t slot_of_tile[world_info::TILES_COUNT];
    // VRAM slot -> world tile id, and how many on-screen cells use it
    EWRAM_BSS uint16_t tile_of_slot[SLOTS];
    EWRAM_BSS uint16_t refs[SLOTS];
    // slots whose count dropped to 0 this frame (still possibly on screen until the next vblank)
    EWRAM_BSS uint16_t pending[SLOTS];
    int pending_count = 0;
    // slots free to reuse, oldest first (ring queue; a slot is queued at most once)
    EWRAM_BSS uint16_t free_slots[SLOTS];
    int free_head = 0, free_count = 0;

    void push_free(unsigned s)
    {
        free_slots[(free_head + free_count) & (SLOTS - 1)] = uint16_t(s);
        ++free_count;
    }

    unsigned pop_free()
    {
        unsigned s = free_slots[free_head];
        free_head = (free_head + 1) & (SLOTS - 1);
        --free_count;
        return s;
    }
    EWRAM_BSS bool queued[SLOTS];

    const bn::tile* world_tiles()
    {
        return reinterpret_cast<const bn::tile*>(world_tiles_bin);
    }

    unsigned stack_entry(const uint8_t* map_bin, const uint8_t* stacks_bin, int cx, int cy)
    {
        int mx = cx >> 1, my = cy >> 1;
        const uint16_t* map = reinterpret_cast<const uint16_t*>(map_bin);
        const uint32_t* stacks = reinterpret_cast<const uint32_t*>(stacks_bin);
        unsigned stack = map[my * world_info::WIDTH + mx];
        return stacks[stack * 4 + (cy & 1) * 2 + (cx & 1)];
    }

    bn::regular_bg_tiles_ptr make_tiles()
    {
        return bn::regular_bg_tiles_ptr::allocate(SLOTS, bn::bpp_mode::BPP_4);
    }
}

world_map::world_map() :
    _palette(bn::bg_palette_ptr::create(bn::bg_palette_item(bn::span<const bn::color>(world_info::PALETTE),
                                                            bn::bpp_mode::BPP_4))),
    _tiles(make_tiles()),
    _below_map(bn::regular_bg_map_ptr::allocate(bn::size(RING, RING), _tiles, _palette)),
    _above_map(bn::regular_bg_map_ptr::allocate(bn::size(RING, RING), _tiles, _palette)),
    _below(bn::regular_bg_ptr::create(0, 0, _below_map)),
    _above(bn::regular_bg_ptr::create(0, 0, _above_map))
{
    _below.set_priority(3);
    _above.set_priority(2);   // roofs and canopies over sprites (which use priority 3)

    for(int i = 0; i < world_info::TILES_COUNT; ++i)
    {
        slot_of_tile[i] = NO_SLOT;
    }

    _vram_tiles = _tiles.vram()->data();
    _vram_cells[0] = _below_map.vram()->data();
    _vram_cells[1] = _above_map.vram()->data();
    _tiles_offset[0] = _below_map.tiles_offset();
    _tiles_offset[1] = _above_map.tiles_offset();
    _bank_offset[0] = _below_map.palette_banks_offset();
    _bank_offset[1] = _above_map.palette_banks_offset();

    // slot 0 holds the blank tile and is never recycled
    _vram_tiles[0] = world_tiles()[0];
    tile_of_slot[0] = 0;
    slot_of_tile[0] = 0;
    free_head = 0;
    free_count = 0;
    pending_count = 0;

    for(int s = SLOTS - 1; s >= 1; --s)
    {
        refs[s] = 0;
        tile_of_slot[s] = NO_SLOT;
        queued[s] = true;
        push_free(unsigned(s));
    }

    for(int i = 0; i < RING * RING; ++i)
    {
        _vram_cells[0][i] = uint16_t(_tiles_offset[0]);   // the blank tile (slot 0), wherever Butano put our tiles
        _vram_cells[1][i] = uint16_t(_tiles_offset[1]);
    }
}

bool world_map::blocked(int tx, int ty) const
{
    if(tx < 0 || ty < 0 || tx >= world_info::WIDTH || ty >= world_info::HEIGHT)
    {
        return true;
    }

    for(const override_cell& o : _overrides)
    {
        if(o.x == tx && o.y == ty && o.layer == 0)
        {
            return o.solid;
        }
    }

    return world_collision_bin[ty * world_info::WIDTH + tx] != 0;
}

int world_map::_acquire(unsigned entry)
{
    unsigned tile_id = entry & 0x7FFF;

    if(tile_id == 0)
    {
        return 0;
    }

    unsigned slot = slot_of_tile[tile_id];

    if(slot != NO_SLOT)
    {
        ++refs[slot];
        return int(slot);
    }

    // take the oldest free slot that nobody picked back up
    while(free_count)
    {
        unsigned s = pop_free();
        queued[s] = false;

        if(refs[s] == 0)
        {
            if(tile_of_slot[s] != NO_SLOT)
            {
                slot_of_tile[tile_of_slot[s]] = NO_SLOT;
            }

            tile_of_slot[s] = uint16_t(tile_id);
            slot_of_tile[tile_id] = uint16_t(s);
            refs[s] = 1;
            _vram_tiles[s] = world_tiles()[tile_id];
            return int(s);
        }
    }

    ++_overflows;
    BN_LOG("tile cache full");
    return 0;
}

void world_map::_release(int slot)
{
    if(slot == 0)
    {
        return;
    }

    if(refs[slot] && --refs[slot] == 0 && ! queued[slot])
    {
        queued[slot] = true;
        pending[pending_count++] = uint16_t(slot);
    }
}

void world_map::_recycle_pending()
{
    for(int i = 0; i < pending_count; ++i)
    {
        push_free(pending[i]);
    }

    pending_count = 0;
}

unsigned world_map::_entry(int layer, int cx, int cy) const
{
    for(const override_cell& o : _overrides)
    {
        if(o.layer == layer && o.x == (cx >> 1) && o.y == (cy >> 1))
        {
            const uint32_t* stacks = reinterpret_cast<const uint32_t*>(layer ? world_above_stacks_bin : world_below_stacks_bin);
            return stacks[o.stack * 4 + (cy & 1) * 2 + (cx & 1)];
        }
    }

    if(layer == 0)
    {
        return stack_entry(world_below_map_bin, world_below_stacks_bin, cx, cy);
    }

    return stack_entry(world_above_map_bin, world_above_stacks_bin, cx, cy);
}

void world_map::clear_override(int tx, int ty)
{
    for(int i = 0; i < _overrides.size(); ++i)
    {
        if(_overrides[i].x == tx && _overrides[i].y == ty)
        {
            _overrides.erase(_overrides.begin() + i);
            _redraw(tx, ty);
            return;
        }
    }
}

void world_map::_redraw(int tx, int ty)
{
    if(! _loaded)
    {
        return;
    }

    for(int cy = ty * 2; cy <= ty * 2 + 1; ++cy)
    {
        for(int cx = tx * 2; cx <= tx * 2 + 1; ++cx)
        {
            if(cx >= _x0 && cx <= _x1 && cy >= _y0 && cy <= _y1)
            {
                _unload_cell(cx, cy);
                _load_cell(cx, cy);
            }
        }
    }
}

void world_map::set_override(int tx, int ty, int stack, bool solid, int layer)
{
    bool found = false;

    for(override_cell& o : _overrides)
    {
        if(o.x == tx && o.y == ty && o.layer == layer)
        {
            o.stack = uint16_t(stack);
            o.solid = solid;
            found = true;
        }
    }

    if(! found && ! _overrides.full())
    {
        _overrides.push_back(override_cell{ int16_t(tx), int16_t(ty), uint16_t(stack), solid, uint8_t(layer) });
    }

    _redraw(tx, ty);
}

void world_map::_load_cell(int cx, int cy)
{
    int ring = (cy & (RING - 1)) * RING + (cx & (RING - 1));

    for(int layer = 0; layer < 2; ++layer)
    {
        unsigned entry = _entry(layer, cx, cy);
        int slot = _acquire(entry);
        // Butano may place our tiles and palette banks anywhere; cells written straight to VRAM need its offsets
        int bank = int((entry >> 20) & 15) + _bank_offset[layer];
        int tile = slot + _tiles_offset[layer];
        _vram_cells[layer][ring] = bn::regular_bg_map_cell(
                    tile | ((entry >> 15) & 1) << 10 | ((entry >> 16) & 1) << 11 | bank << 12);
    }
}

void world_map::_unload_cell(int cx, int cy)
{
    int ring = (cy & (RING - 1)) * RING + (cx & (RING - 1));

    for(int layer = 0; layer < 2; ++layer)
    {
        _release((_vram_cells[layer][ring] & 0x3FF) - _tiles_offset[layer]);
    }
}

void world_map::set_view(int x, int y)
{
    // the slots freed last frame are off screen now
    _recycle_pending();

    int nx0 = x >> 3, ny0 = y >> 3;
    int nx1 = (x + 239) >> 3, ny1 = (y + 159) >> 3;

    if(_loaded)
    {
        for(int cy = _y0; cy <= _y1; ++cy)
        {
            for(int cx = _x0; cx <= _x1; ++cx)
            {
                if(cx < nx0 || cx > nx1 || cy < ny0 || cy > ny1)
                {
                    _unload_cell(cx, cy);
                }
            }
        }
    }

    for(int cy = ny0; cy <= ny1; ++cy)
    {
        for(int cx = nx0; cx <= nx1; ++cx)
        {
            if(! _loaded || cx < _x0 || cx > _x1 || cy < _y0 || cy > _y1)
            {
                _load_cell(cx, cy);
            }
        }
    }

    _x0 = nx0;
    _y0 = ny0;
    _x1 = nx1;
    _y1 = ny1;
    _loaded = true;

    // a 256x256 regular bg at (0, 0) puts its pixel (128, 128) at the screen center (120, 80),
    // so the screen's top-left shows map pixel (8, 48); the map wraps every 256 pixels
    _below.set_position(8 - x, 48 - y);
    _above.set_position(8 - x, 48 - y);
}

void world_map::check() const
{
    for(int cy = _y0; cy <= _y1; ++cy)
    {
        for(int cx = _x0; cx <= _x1; ++cx)
        {
            int ring = (cy & (RING - 1)) * RING + (cx & (RING - 1));

            for(int layer = 0; layer < 2; ++layer)
            {
                unsigned entry = _entry(layer, cx, cy);
                unsigned expected = entry & 0x7FFF;
                bn::regular_bg_map_cell cell = _vram_cells[layer][ring];
                int slot = (cell & 0x3FF) - _tiles_offset[layer];
                unsigned actual = slot == 0 ? 0 : tile_of_slot[slot];
                BN_ASSERT(actual == expected, "cell ", cx, ",", cy, " layer ", layer, " shows ", actual, " not ", expected);
                BN_ASSERT(slot == 0 || refs[slot] > 0, "slot ", slot, " on screen with no refs");
                BN_ASSERT((cell >> 12) == int((entry >> 20) & 15) + _bank_offset[layer], "bank");
            }
        }
    }

    BN_ASSERT(_overflows == 0, "tile cache overflowed");
}
