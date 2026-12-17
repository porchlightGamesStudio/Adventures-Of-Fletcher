#pragma once

// The GBA-style location sign (engine.js showSign, the .sign banner): a cream box with a blue border that slides
// down from the top-left corner with a street's name (or a sound hint), stays 2.2 s and slides back up.
// It uses the fourth background layer, so it only shows over the world (hide() before a full-screen page).

#include "bn_optional.h"
#include "bn_regular_bg_map_ptr.h"
#include "bn_regular_bg_ptr.h"
#include "bn_regular_bg_tiles_ptr.h"
#include "bn_bg_palette_ptr.h"
#include "bn_sprite_ptr.h"
#include "bn_string_view.h"
#include "bn_vector.h"

class sign_banner
{

public:
    void show(const bn::string_view& text);

    // once a frame
    void update();

    void hide();

    // how far down the screen it reaches now (0: not up)
    [[nodiscard]] int bottom() const
    {
        return _parts ? _height : 0;
    }

    // its right edge on the screen
    [[nodiscard]] int right() const
    {
        return _right;
    }

private:
    struct parts
    {
        bn::bg_palette_ptr palette;
        bn::regular_bg_tiles_ptr tiles;
        bn::regular_bg_map_ptr map;
        bn::regular_bg_ptr bg;
        bn::vector<bn::sprite_ptr, 24> text;
        bn::vector<int, 24> text_y;
    };

    bn::optional<parts> _parts;
    int _height = 0;     // in pixels, from the screen's top
    int _right = 0;
    int _clock = 0;      // frames since it was shown
    void _place(int drop);
};
