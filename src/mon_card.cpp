#include "mon_card.h"

#include "bn_sprite_font.h"
#include "bn_sprite_palette_item.h"
#include "bn_sprite_palette_ptr.h"
#include "bn_sprite_text_generator.h"
#include "bn_string.h"

#include "bn_sprite_items_mon_card.h"
#include "bn_sprite_items_type_pill.h"
#include "fonts.h"
#include "mon_art.h"
#include "mon_data.h"

namespace
{
    using namespace mon_data;

    constexpr bn::color rgb(int r, int g, int b)
    {
        return bn::color(r >> 3, g >> 3, b >> 3);
    }

    constexpr const bn::sprite_font& FONT = fonts::FONT_SMALL;

    // color 0 (transparent) is the dialog's cream so the same colors share one sprite palette everywhere
    // fonts.h: ink in color 1, the drop shadow in 12
#define TEXT_COLOR(name, c, s) \
    constexpr bn::color name##_COLORS[16] = { rgb(0xf8, 0xf4, 0xe8), c, c, c, c, c, c, c, c, c, c, c, s, c, c, c }; \
    constexpr bn::sprite_palette_item name(name##_COLORS, bn::bpp_mode::BPP_4);

    TEXT_COLOR(INK, rgb(0x2a, 0x2a, 0x33), rgb(0xd8, 0xd2, 0xc4))     // --banner-ink
    TEXT_COLOR(WHITE, rgb(0xff, 0xff, 0xff), rgb(0x40, 0x40, 0x50))
#undef TEXT_COLOR

    // TYPES[...].color, in TYPE_NAMES order
    constexpr bn::color TYPE_COLORS[TYPES] = {
        rgb(0x9a, 0x94, 0x88), rgb(0xe8, 0x64, 0x3a), rgb(0x3f, 0x86, 0xe0), rgb(0x4f, 0xa6, 0x4a), rgb(0xd8, 0xa8, 0x10),
        rgb(0x8a, 0xa2, 0x1e), rgb(0x7f, 0x96, 0xe6), rgb(0xb8, 0x8a, 0x3a), rgb(0xc0, 0x3a, 0x2c), rgb(0x9a, 0x48, 0xa6),
        rgb(0x6a, 0x54, 0x46), rgb(0x6c, 0x5a, 0x9c), rgb(0x8a, 0x8c, 0xa8), rgb(0xe0, 0x7a, 0xa8)
    };

    // .mon-card at 240x160: top 6%, 34% wide; its border (3), padding (10 on top, 7 at the sides and bottom), the
    // picture at 80% of the inside (49 px: the 40 px art at 1.25), a 3 px gap and the name row
    constexpr int TOP = 10, MIN_W = 82, H = 86, ART_Y = TOP + 3 + 10 + 24, ROW_Y = TOP + 3 + 10 + 49 + 3;
    constexpr int Z_CARD = 6, Z_ART = 5, Z_TEXT = 4;

    void place(bn::sprite_ptr& s, int left, int top, int w, int h, int z)
    {
        s.set_position(left + w / 2 - 120, top + h / 2 - 80);
        s.set_bg_priority(0);
        s.set_z_order(z);
    }
}

void mon_card::show(int species, int phase)
{
    hide();

    if(species < 0 || species >= MONS)
    {
        return;
    }

    const mon& d = MON_LIST[species];
    int ph = d.phases ? bn::max(0, bn::min(phase, d.phases - 1)) : 0;
    bn::sprite_text_generator gen(FONT);
    gen.set_left_alignment();
    gen.set_bg_priority(0);
    gen.set_z_order(Z_TEXT);

    // .mon-meta: the name (with its look after a middle dot), then the type pill
    const char* look = d.phases ? PHASE_LABELS[d.phase_label[ph]] : nullptr;
    bn::string<32> types = TYPE_NAMES[d.type1];

    if(d.type2 < TYPES)
    {
        types += '/';
        types += TYPE_NAMES[d.type2];
    }

    constexpr int DOT = 12;   // " · "
    int name_w = gen.width(d.name) + (look ? DOT + gen.width(look) : 0);
    int pill_w = bn::max(32, gen.width(types) + 6);
    int row_w = name_w + 4 + pill_w;
    int w = bn::min(128, bn::max(MIN_W, row_w + 20));
    int left = 120 - w / 2;

    // the panel: its four corners, overlapping
    constexpr int CORNER = 64;
    int xs[2] = { left, left + w - CORNER };
    int ys[2] = { TOP, TOP + H - CORNER };

    for(int i = 0; i < 4; ++i)
    {
        if(bn::optional<bn::sprite_ptr> s = bn::sprite_items::mon_card.create_sprite_optional(0, 0, i))
        {
            place(*s, xs[i % 2], ys[i / 2], CORNER, CORNER, Z_CARD);
            _sprites.push_back(bn::move(*s));
        }
    }

    // the picture
    if(bn::optional<bn::sprite_ptr> s = mon_art::FRONT[d.art[ph]]->create_sprite_optional(0, 0))
    {
        if(! _scale)
        {
            _scale = bn::sprite_affine_mat_ptr::create();
            _scale->set_scale(bn::fixed(1.25));
        }

        s->set_affine_mat(*_scale);
        place(*s, 120 - 32, ART_Y - 32, 64, 64, Z_ART);
        _sprites.push_back(bn::move(*s));
    }

    // the row
    int x = 120 - row_w / 2;
    gen.set_palette_item(INK);
    gen.generate_top_left(x, ROW_Y, d.name, _sprites);

    if(look)
    {
        int nx = x + gen.width(d.name);
        gen.generate_top_left(nx + DOT / 2 - 1, ROW_Y - 3, ".", _sprites);
        gen.generate_top_left(nx + DOT, ROW_Y, look, _sprites);
    }

    int pill_x = x + name_w + 4;
    bn::color pill_colors[16];

    for(bn::color& c : pill_colors)
    {
        c = TYPE_COLORS[d.type1 < TYPES ? d.type1 : 0];
    }

    bn::sprite_palette_ptr pill_palette = bn::sprite_palette_ptr::create(
            bn::sprite_palette_item(bn::span<const bn::color>(pill_colors), bn::bpp_mode::BPP_4));

    for(int px = pill_x; ; px += 16)
    {
        int right = pill_x + pill_w;
        bool last = px + 16 >= right;
        int at = last ? right - 16 : px;
        int frame = px == pill_x ? 0 : last ? 2 : 1;

        if(bn::optional<bn::sprite_ptr> s = bn::sprite_items::type_pill.create_sprite_optional(0, 0, frame))
        {
            s->set_palette(pill_palette);
            place(*s, at, ROW_Y - 4, 16, 16, Z_ART);
            _sprites.push_back(bn::move(*s));
        }

        if(last)
        {
            break;
        }
    }

    gen.set_palette_item(WHITE);
    gen.generate_top_left(pill_x + (pill_w - gen.width(types)) / 2, ROW_Y, types, _sprites);
}

void mon_card::hide()
{
    _sprites.clear();
}
