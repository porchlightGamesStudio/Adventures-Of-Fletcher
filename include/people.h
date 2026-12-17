#pragma once

// People and pets that walk around (WalkScene's NPCs, the family pets and the partner who follows Fletcher).

#include "bn_sprite_ptr.h"
#include "bn_color.h"
#include "bn_sprite_item.h"
#include "bn_optional.h"
#include "bn_vector.h"
#include "bn_random.h"

enum dir { DOWN = 0, UP = 1, LEFT = 2, RIGHT = 3 };

constexpr int DIR_DX[4] = { 0, 0, -1, 1 };
constexpr int DIR_DY[4] = { 1, -1, 0, 0 };
constexpr int OPPOSITE[4] = { UP, DOWN, RIGHT, LEFT };

enum species { PEPPER = 0, FLINT = 1, CINDER = 2, NO_SPECIES = -1 };

const bn::sprite_item& pet_item(int species);

// Sprite stacking: walkers lower on the screen draw in front (the web game's ySort). Lower z draws on top.
int walker_z(int py);

// The dusk and night wash outdoors (engine.js nightShade, a multiply over the view), as a fade on each palette.
// draw_scene sets it every frame (no wash indoors); the walkers' draw() put it on their sprites.
void set_shade(bn::color color, bn::fixed intensity);
void shade(bn::sprite_ptr& sprite);

// Indoors, walkers go behind or in front of the furniture each on their own (room_view::behind); outdoors
// (nullptr) every walker is at bg priority 3. Set when a room is entered or left.
class room_view;
void set_room_tops(const bn::optional<room_view>* room);

// a walker at room pixel (px, py): its bg priority
[[nodiscard]] int walker_priority(int px, int py);

// Sprites draw in bg priority order before z order, so two walkers that overlap on screen must share a priority
// or the one behind can end up on top (Flint over Fletcher, Mom over him as he walks past). After every walker
// is drawn, add_layered() each one; settle_layers() then puts a walker that overlaps someone in front of it at
// 3 under the furniture too.
void add_layered(bn::sprite_ptr& sprite, int px, int py);
void settle_layers();
[[nodiscard]] bn::color shade_color();
[[nodiscard]] bn::fixed shade_intensity();

// A person (32x32 sheet, rows down/up/left/right, 3 frames each) walking tile by tile.
class person
{

public:
    int id = 0;
    int tx = 0, ty = 0;
    int facing = DOWN;
    bool wander = false;
    int wait = 0;                          // frames until the next pacing decision
    bn::vector<int, 48> path;              // directions still to walk (npcPath)

    person(int id, const bn::sprite_item& item, int tx, int ty, int facing, bool wander);

    [[nodiscard]] bool moving() const
    {
        return _steps != 0;
    }

    // world/room pixel of the tile top-left the person is drawn at
    [[nodiscard]] int px() const
    {
        return _px;
    }

    [[nodiscard]] int py() const
    {
        return _py;
    }

    void step(int dir, int frames);
    void face(int dir);
    void update();
    // left, top: screen pixel of the room/world origin (already minus the view)
    void draw(int left, int top);

    [[nodiscard]] bn::sprite_ptr& sprite()
    {
        return _sprite;
    }

private:
    const bn::sprite_item* _item;
    bn::sprite_ptr _sprite;
    int _px, _py, _from_x = 0, _from_y = 0;
    int _step = 0, _steps = 0;
    int _anim_clock = 0, _anim = 0;
};

// A pet sitting in the house (Room.pets), waiting to be picked.
class house_pet
{

public:
    int species;
    int tx, ty;

    house_pet(int species, int tx, int ty);
    void draw(int left, int top);

    [[nodiscard]] bn::sprite_ptr& sprite()
    {
        return _sprite;
    }

private:
    bn::sprite_ptr _sprite;
};

// The partner walking one step behind Fletcher (WalkScene.moveFollower / followerIdle / petFacing).
class follower
{

public:
    int species;
    int tx, ty;
    int facing = DOWN;
    bool hidden = false;   // tucked in under Fletcher until he takes a step (through doors and stairs)

    follower(int species, int tx, int ty, int facing, bool hidden);

    [[nodiscard]] bool moving() const
    {
        return _steps != 0;
    }

    [[nodiscard]] int px() const
    {
        return _px;
    }

    [[nodiscard]] int py() const
    {
        return _py;
    }

    // Fletcher starts a step that takes `frames`: the partner steps into the tile he is leaving.
    // hop: over a ledge after him (two tiles down, in an arc)
    void follow(int to_x, int to_y, int frames, bool fast, bool hop = false);
    void turn(int dir);
    void update(bool player_moving);
    void draw(int left, int top);

    [[nodiscard]] bn::sprite_ptr& sprite()
    {
        return _sprite;
    }

private:
    bn::sprite_ptr _sprite;
    int _px, _py, _from_x = 0, _from_y = 0;
    int _step = 0, _steps = 0;
    bool _hop = false;
    bool _fast = false;
    int _anim_clock = 0, _anim = 0;
};
