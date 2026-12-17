#include "people.h"

#include "room_view.h"

#include "bn_math.h"
#include "bn_sprite_palette_ptr.h"

#include "bn_sprite_items_pet_pepper.h"
#include "bn_sprite_items_pet_flint.h"
#include "bn_sprite_items_pet_cinder.h"

namespace
{
    constexpr int TILE = 16;
    constexpr int WALK_CYCLE[4] = { 1, 0, 2, 0 };          // [r + 1, r, r + 2, r] at 8 fps
    constexpr int ANIM_FRAMES = 15;                        // 8 fps, in half frames (see main.cpp)

    // the pets' sheets (engine.js PET_IDLE, PET_ANIM, PET_RUN)
    constexpr int PET_IDLE[4] = { 0, 3, 6, 10 };
    constexpr int PET_ANIM[4][4] = { { 1, 0, 2, 0 }, { 4, 3, 5, 3 }, { 6, 7, 8, 9 }, { 10, 11, 12, 13 } };
    constexpr int PET_RUN[4][4] = { { 1, 0, 2, 0 }, { 4, 3, 5, 3 }, { 14, 15, 16, 17 }, { 18, 19, 20, 21 } };
}

const bn::sprite_item& pet_item(int species)
{
    switch(species)
    {
    case FLINT:
        return bn::sprite_items::pet_flint;

    case CINDER:
        return bn::sprite_items::pet_cinder;

    default:
        return bn::sprite_items::pet_pepper;
    }
}

namespace
{
    bn::color wash_color;
    bn::fixed wash_intensity;
}

void set_shade(bn::color color, bn::fixed intensity)
{
    wash_color = color;
    wash_intensity = intensity;
}

bn::color shade_color()
{
    return wash_color;
}

bn::fixed shade_intensity()
{
    return wash_intensity;
}

void shade(bn::sprite_ptr& sprite)
{
    bn::sprite_palette_ptr palette = sprite.palette();

    if(palette.fade_intensity() != wash_intensity || palette.fade_color() != wash_color)
    {
        palette.set_fade(wash_color, wash_intensity);
    }
}

namespace
{
    const bn::optional<room_view>* tops_room = nullptr;
}

void set_room_tops(const bn::optional<room_view>* room)
{
    tops_room = room;
}

int walker_priority(int px, int py)
{
    return tops_room && tops_room->has_value() && ! (*tops_room)->behind(px, py) ? 2 : 3;
}

namespace
{
    struct layered
    {
        bn::sprite_ptr* sprite;
        int px, py;
    };

    bn::vector<layered, 16> layer_list;
}

void add_layered(bn::sprite_ptr& sprite, int px, int py)
{
    if(! layer_list.full())
    {
        layer_list.push_back({ &sprite, px, py });
    }
}

void settle_layers()
{
    bool changed = true;

    while(changed)
    {
        changed = false;

        for(layered& back : layer_list)
        {
            if(back.sprite->bg_priority() != 2 || ! back.sprite->visible())
            {
                continue;
            }

            for(const layered& front : layer_list)
            {
                // front is lower on the screen, under the furniture, and close enough for the sprites to touch
                if(front.py > back.py && front.sprite->bg_priority() == 3 && front.sprite->visible() &&
                   bn::abs(front.px - back.px) < 26 && front.py - back.py < 30)
                {
                    back.sprite->set_bg_priority(3);
                    changed = true;
                    break;
                }
            }
        }
    }

    layer_list.clear();
}

int walker_z(int py)
{
    return 200 - py / 2;   // py in pixels on screen (about -64..224)
}

// ---------------------------------------------------------------- person

person::person(int id_, const bn::sprite_item& item, int tx_, int ty_, int facing_, bool wander_) :
    id(id_), tx(tx_), ty(ty_), facing(facing_), wander(wander_),
    _item(&item),
    _sprite(item.create_sprite(0, 0, facing_ * 3)),
    _px(tx_ * TILE), _py(ty_ * TILE)
{
}

void person::step(int dir, int frames)
{
    facing = dir;
    _from_x = tx * TILE;
    _from_y = ty * TILE;
    tx += DIR_DX[dir];
    ty += DIR_DY[dir];
    _step = 0;
    _steps = frames;
}

void person::face(int dir)
{
    facing = dir;
}

void person::update()
{
    if(! _steps)
    {
        _anim = 0;
        _anim_clock = 0;
        return;
    }

    ++_step;
    _px = _from_x + (tx * TILE - _from_x) * _step / _steps;
    _py = _from_y + (ty * TILE - _from_y) * _step / _steps;
    _anim_clock += 2 * 16 / _steps;

    if(_anim_clock >= ANIM_FRAMES)
    {
        _anim_clock -= ANIM_FRAMES;
        _anim = (_anim + 1) % 4;
    }

    if(_step == _steps)
    {
        _steps = 0;
    }
}

void person::draw(int left, int top)
{
    int frame = facing * 3 + (_steps ? WALK_CYCLE[_anim] : 0);
    _sprite.set_tiles(_item->tiles_item(), frame);
    // origin (0.5, 0.75) at the tile center: sprite center 8 px above it
    _sprite.set_position(left + _px + TILE / 2 - 120, top + _py - 80);
    _sprite.set_z_order(walker_z(top + _py));
    _sprite.set_bg_priority(walker_priority(_px, _py));
    shade(_sprite);
}

// ---------------------------------------------------------------- house_pet

house_pet::house_pet(int species_, int tx_, int ty_) :
    species(species_), tx(tx_), ty(ty_),
    _sprite(pet_item(species_).create_sprite(0, 0, PET_IDLE[DOWN]))
{
}

void house_pet::draw(int left, int top)
{
    // the 24x24 frame's anchor (12, 16) sits on the tile center: sprite center 4 px above it
    _sprite.set_position(left + tx * TILE + TILE / 2 - 120, top + ty * TILE + 4 - 80);
    _sprite.set_z_order(walker_z(top + ty * TILE));
    _sprite.set_bg_priority(walker_priority(tx * TILE, ty * TILE));
    shade(_sprite);
}

// ---------------------------------------------------------------- follower

follower::follower(int species_, int tx_, int ty_, int facing_, bool hidden_) :
    species(species_), tx(tx_), ty(ty_), facing(facing_), hidden(hidden_),
    _sprite(pet_item(species_).create_sprite(0, 0, PET_IDLE[facing_])),
    _px(tx_ * TILE), _py(ty_ * TILE)
{
}

void follower::follow(int to_x, int to_y, int frames, bool fast, bool hop)
{
    if(to_x == tx && to_y == ty)
    {
        return;
    }

    int dx = to_x - tx, dy = to_y - ty;

    if(hop && dx == 0 && dy == 2)
    {
        // moveFollower: over a ledge after him, quicker when he's running or riding
        hidden = false;
        facing = DOWN;
        _from_x = tx * TILE;
        _from_y = ty * TILE;
        ty = to_y;
        _step = 0;
        _steps = bn::min(32, bn::max(16, frames * 5 / 2));
        _fast = false;
        _hop = true;
        return;
    }

    if((dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy) != 1)
    {
        // got separated: hop right behind him
        tx = to_x;
        ty = to_y;
        _px = tx * TILE;
        _py = ty * TILE;
        _steps = 0;
        return;
    }

    hidden = false;
    facing = dx > 0 ? RIGHT : dx < 0 ? LEFT : dy > 0 ? DOWN : UP;
    _from_x = tx * TILE;
    _from_y = ty * TILE;
    tx = to_x;
    ty = to_y;
    _step = 0;
    _steps = frames;
    _fast = fast;
}

void follower::turn(int dir)
{
    facing = dir;
}

void follower::update(bool player_moving)
{
    if(! _steps)
    {
        if(! player_moving)
        {
            _anim = 0;
            _anim_clock = 0;
        }

        return;
    }

    ++_step;
    _px = _from_x + (tx * TILE - _from_x) * _step / _steps;
    _py = _from_y + (ty * TILE - _from_y) * _step / _steps;
    // anims.timeScale: WALK_MS / ms, and 0.6 of that for the sideways run cycle
    _anim_clock += _fast ? 2 * 16 * 6 / (_steps * 10) : 2 * 16 / _steps;

    if(_anim_clock >= ANIM_FRAMES)
    {
        _anim_clock -= ANIM_FRAMES;
        _anim = (_anim + 1) % 4;
    }

    if(_step == _steps)
    {
        _steps = 0;
        _hop = false;
    }
}

void follower::draw(int left, int top)
{
    bool sideways = facing == LEFT || facing == RIGHT;
    int frame = _steps ? (_fast && sideways ? PET_RUN[facing][_anim] : PET_ANIM[facing][_anim]) : PET_IDLE[facing];
    _sprite.set_tiles(pet_item(species).tiles_item(), frame);
    _sprite.set_visible(! hidden);
    int lift = _hop && _steps ? 40 * _step * (_steps - _step) / (_steps * _steps) : 0;   // up to 10 px mid-hop
    _sprite.set_position(left + _px + TILE / 2 - 120, top + _py + 4 - 80 - lift);
    _sprite.set_z_order(walker_z(top + _py));
    _sprite.set_bg_priority(walker_priority(_px, _py));
    shade(_sprite);
}
