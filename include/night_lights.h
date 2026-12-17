#pragma once

#include "bn_color.h"
#include "bn_fixed.h"
#include "bn_optional.h"
#include "bn_sprite_affine_mat_ptr.h"
#include "bn_sprite_palette_ptr.h"
#include "bn_sprite_ptr.h"
#include "bn_sprite_tiles_ptr.h"
#include "bn_vector.h"

// engine.js setupLights / drawLights: after dusk, windows, porch lanterns and street lamps light up, each with a
// soft pool of light around it, and a little moonlight follows Fletcher. The web game cuts the lights out of a
// multiplied night shade; here the pools are sprites added onto the (palette-washed) screen.
class night_lights
{

public:
    // Under the trees (setupGloom, and Zone 7's drawDeep): the shade (a fade to black, 0..1000) with holes cut out
    // of it (sprite window circles): around Fletcher, the HEADLAMP's beam the way he faces, and (the Dark Forest)
    // the cabin's lights and lanterns. The text box and the street sign stay out of the shade.
    struct forest
    {
        int shade = 0;          // 0..1000 (0: no shade)
        int circle = 0;         // the radius of the light around Fletcher
        bool beam = false;      // the HEADLAMP
        int beam_dx = 0, beam_dy = 1;
        bool cabin = false;     // the Dark Forest: Conrad's cabin lights and lit lanterns
        int lanterns = 0;       // game.lanterns
        int ui_top = 0;         // the street sign's bottom (0: none) and right edge
        int ui_right = 0;
        int ui_bottom = 160;    // the text box's top (160: none)
        int fireflies = 0;      // how many Glowbugs blink around Fletcher (the Dark Forest, 0..9)
    };

    night_lights() = default;
    ~night_lights();
    night_lights(const night_lights&) = delete;
    night_lights& operator=(const night_lights&) = delete;

    // Mom's headlights (makeCar car.beams): pools just ahead of the car's nose, in world pixels (count 0 to 2)
    void set_beams(int count, int ax = 0, int ay = 0, int bx = 0, int by = 0)
    {
        _beam_count = count;
        _beams[0][0] = ax;
        _beams[0][1] = ay;
        _beams[1][0] = bx;
        _beams[1][1] = by;
    }

    // view: the world pixel at the screen's top-left; player: Fletcher's center in world pixels
    void update(int view_x, int view_y, int player_x, int player_y, bn::color wash, bn::fixed wash_k,
                const forest* woods = nullptr);

private:
    static constexpr int MAX_GLOWS = 24, MAX_POOLS = 12, KINDS = 4, MAX_HOLES = 16, MAX_FLIES = 9, MAX_QUADS = 32;

    // a firefly (engine.js fireflies): where it is and how fast it drifts (1/16 px), how long it's been lit (frames)
    struct fly
    {
        int x = 0, y = 0, vx = 0, vy = 0, t = 0, life = 0;
    };

    struct glow_sprite
    {
        bn::sprite_ptr sprite;
        int frame;
    };

    bn::vector<glow_sprite, MAX_GLOWS> _glows;
    bn::vector<bn::sprite_ptr, MAX_POOLS> _pools;
    bn::optional<bn::sprite_tiles_ptr> _light_tiles;
    bn::optional<bn::sprite_palette_ptr> _palettes[KINDS];
    bn::optional<bn::sprite_affine_mat_ptr> _mats[KINDS];
    int _levels[KINDS] = { -1, -1, -1, -1 };
    bn::vector<bn::sprite_ptr, MAX_HOLES> _holes;
    bn::vector<bn::sprite_affine_mat_ptr, MAX_HOLES> _hole_mats;
    bn::vector<bn::sprite_ptr, MAX_QUADS> _quads;   // the fixed lights' holes, a quarter circle each
    bool _shaded = false;
    int _beam_count = 0;
    int _beams[2][2] = {};
    fly _flies[MAX_FLIES];
    bn::vector<bn::sprite_ptr, MAX_FLIES> _fly_sprites;    // the glow
    bn::vector<bn::sprite_ptr, MAX_FLIES> _fly_windows;    // the same shape, out of the shade
    unsigned _seed = 12345;

    int _rand(int n);   // 0..n-1
    void _fireflies(int view_x, int view_y, int want);

    void _shade(int view_x, int view_y, int player_x, int player_y, const forest& woods);
    void _unshade();
};
