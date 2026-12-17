#pragma once

// The critter card over the dialog box (engine.js say opts.sprite, .mon-card): the critter's picture, its name (and
// look: "Pepper · Young") and its type, in a little panel at the top middle of the screen while the lines are up.

#include "bn_optional.h"
#include "bn_sprite_affine_mat_ptr.h"
#include "bn_sprite_ptr.h"
#include "bn_vector.h"

class mon_card
{

public:
    // phase: which look (0 the first; ignored for critters with one look)
    void show(int species, int phase);
    void hide();

private:
    bn::vector<bn::sprite_ptr, 24> _sprites;
    bn::optional<bn::sprite_affine_mat_ptr> _scale;
};
