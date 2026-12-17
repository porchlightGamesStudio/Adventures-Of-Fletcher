#pragma once

// The port's text fonts (tools/make_fonts.py): classic handheld RPG style, ink in color 1 and a drop shadow in color 12.
// FONT_NORMAL: dialog, battle text, titles and lists. FONT_SMALL: menu details, help bars and labels.

#include "bn_sprite_font.h"
#include "bn_utf8_characters_map.h"
#include "bn_sprite_items_font_normal.h"
#include "bn_sprite_items_font_small.h"

namespace fonts
{
    constexpr bn::utf8_character UTF8_CHARACTERS[] = {
        "Á", "É", "Í", "Ó", "Ú", "Ü", "Ñ", "á", "é", "í", "ó", "ú", "ü", "ñ", "¡", "¿"
    };

    constexpr bn::span<const bn::utf8_character> UTF8_SPAN(UTF8_CHARACTERS);
    constexpr auto UTF8_MAP = bn::utf8_characters_map<UTF8_SPAN>();

    constexpr int8_t FONT_NORMAL_WIDTHS[] = { 4, 2, 4, 6, 6, 6, 6, 2, 3, 3, 6, 6, 3, 5, 2, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 2, 3, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 4, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 3, 5, 3, 6, 6, 3, 5, 5, 5, 5, 5, 4, 5, 5, 2, 3, 5, 2, 6, 5, 5, 5, 5, 5, 5, 4, 5, 6, 6, 6, 5, 5, 4, 2, 4, 6, 6, 6, 4, 6, 6, 6, 6, 5, 5, 2, 5, 5, 5, 5, 2, 6 };
    constexpr int8_t FONT_SMALL_WIDTHS[] = { 3, 2, 4, 6, 4, 5, 5, 2, 3, 3, 4, 4, 3, 4, 2, 4, 5, 4, 5, 5, 5, 5, 5, 5, 5, 5, 2, 3, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 4, 5, 5, 5, 6, 5, 5, 5, 5, 5, 5, 6, 5, 6, 6, 6, 6, 5, 3, 4, 3, 4, 5, 3, 5, 5, 4, 5, 5, 4, 5, 5, 2, 3, 5, 2, 6, 5, 5, 5, 5, 4, 4, 4, 5, 6, 6, 5, 5, 5, 3, 2, 3, 5, 5, 5, 4, 5, 5, 5, 5, 5, 5, 2, 5, 5, 5, 5, 2, 5 };

    constexpr bn::sprite_font FONT_NORMAL(bn::sprite_items::font_normal, UTF8_MAP.reference(), FONT_NORMAL_WIDTHS);
    constexpr bn::sprite_font FONT_SMALL(bn::sprite_items::font_small, UTF8_MAP.reference(), FONT_SMALL_WIDTHS);
}
