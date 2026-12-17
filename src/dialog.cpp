#include "save.h"
#include "dialog.h"
#include "faces.h"
#include "bn_sprite_items_speaker_tag.h"

#include "input.h"
#include "bn_color.h"
#include "bn_sprite_palette_item.h"

#include "bn_regular_bg_items_dialog_box.h"
#include "bn_sprite_items_dialog_more.h"
#include "sound.h"
#include "bn_sprite_items_choice_box.h"
#include "bn_sprite_items_choice_cursor.h"
#include "fonts.h"

namespace
{
    // Text area inside the box (screen pixels), from tools/export_ui.py's box and the web CSS padding.
    constexpr int TEXT_LEFT = 17;
    constexpr int TEXT_TOP = 117;
    constexpr int ROW_HEIGHT = 16;
    constexpr int TEXT_WIDTH = 197;        // leaves room for the arrow on the right
    constexpr int ROWS_PER_PAGE = 2;

    // 24 ms a letter at 59.73 fps: 5 letters every 7 frames
    // letters every 7 frames for each Text Speed (TEXT_MS: Slow 45 ms, Normal 24, Fast 10 a letter; Instant)
    constexpr int SPEEDS[4] = { 3, 5, 12, 1000 };

    int letters_per_7_frames()
    {
        return SPEEDS[save::opts().text];
    }
    constexpr int BOB_FRAMES = 18;         // CSS: bob .6s steps(2)

    // YES / NO box (graphics/choice_box.bmp, 45x40 in a 64x64 sprite) above the dialog's right end
    constexpr int CHOICE_LEFT = 189;
    constexpr int CHOICE_TOP = 70;
    constexpr int CHOICE_TEXT_LEFT = CHOICE_LEFT + 16;
    constexpr int CHOICE_ROW_TOP[2] = { CHOICE_TOP + 4, CHOICE_TOP + 19 };

    // fonts.h: ink in color 1, its shadow in 12 (a drop shadow, a shade darker than the cream box)
    constexpr bn::color INK(0x2a >> 3, 0x2a >> 3, 0x33 >> 3);
    constexpr bn::color CREAM(0xf8 >> 3, 0xf4 >> 3, 0xe8 >> 3);
    constexpr bn::color SHADE(0xd8 >> 3, 0xd2 >> 3, 0xc4 >> 3);
    constexpr bn::color TEXT_COLORS[16] = {
        CREAM, INK, INK, INK, INK, INK, INK, INK, INK, INK, INK, INK, SHADE, INK, INK, INK
    };
    constexpr bn::sprite_palette_item TEXT_PALETTE(TEXT_COLORS, bn::bpp_mode::BPP_4);

    int letters(const bn::string<64>& row)
    {
        return row.size();
    }
}

dialog::dialog() :
    _text(fonts::FONT_NORMAL),
    _ink(TEXT_PALETTE.create_palette()),
    _box(bn::regular_bg_items::dialog_box.create_bg(0, 0)),
    _more(bn::sprite_items::dialog_more.create_sprite(0, 0)),
    _cursor(bn::sprite_items::choice_cursor.create_sprite(0, 0))
{
    _cursor.set_bg_priority(0);
    _cursor.set_visible(false);
    _text.set_left_alignment();
    _text.set_bg_priority(0);
    _text.set_palette_item(TEXT_PALETTE);
    _box.set_priority(0);
    _box.set_visible(false);
    _more.set_bg_priority(0);
    _more.set_visible(false);
    // arrow: right .6em, bottom .3em inside the box
    _more.set_position(220 - 120, 144 - 80);
}

void dialog::_wrap(const bn::string_view& line)
{
    bn::string<64> row;
    bn::string<64> word;

    auto flush_word = [&]()
    {
        if(word.empty())
        {
            return;
        }

        // (a row that can't hold the word at all breaks too, before the string could overflow)
        bool room = row.size() + 1 + word.size() <= row.max_size();
        bn::string<64> test = row;

        if(room)
        {
            if(! test.empty())
            {
                test.push_back(' ');
            }

            test.append(word);
        }

        if(! row.empty() && (! room || _text.width(test) > TEXT_WIDTH))
        {
            if(! _rows.full())
            {
                _rows.push_back(row);
            }
            row = word;
        }
        else
        {
            row = test;
        }

        word.clear();
    };

    for(char c : line)
    {
        if(c == ' ')
        {
            flush_word();
        }
        else if(! word.full())
        {
            word.push_back(c);
        }
    }

    flush_word();

    if(! row.empty() && ! _rows.full())
    {
        _rows.push_back(row);
    }
}

void dialog::_begin()
{
    _answer = false;   // a question with no lines can't keep an old answer
    _rows.clear();
    _page_starts.clear();
    _line_starts.clear();
}

void dialog::_add_line(const bn::string_view& line)
{
    int first = _rows.size();
    _wrap(line);

    if(first < _rows.size())
    {
        _line_starts.push_back(first);
    }

    // each line starts a new page, and long lines take several pages
    for(int r = first; r < _rows.size(); r += ROWS_PER_PAGE)
    {
        if(! _page_starts.full())
        {
            _page_starts.push_back(r);
        }
    }
}

void dialog::_show()
{
    _hold = false;
    _page = 0;
    _open = ! _page_starts.empty();
    _box.set_visible(_open);
    _tag.clear();

    bool narration = ! _rows.empty() && bn::string_view(_rows[0]).starts_with("Fletcher ");

    if(_open && ! narration && _next_speaker >= 0 && _next_speaker < faces::COUNT)
    {
        // speakerEl: the face and the name in a little panel over the box's left end
        constexpr int X = 4, Y = 64;

        for(int i = 0; i < 2; ++i)
        {
            if(bn::optional<bn::sprite_ptr> s = bn::sprite_items::speaker_tag.create_sprite_optional(X + i * 64 + 32 - 120, Y + 32 - 80, i))
            {
                s->set_bg_priority(0);
                s->set_z_order(2);
                _tag.push_back(bn::move(*s));
            }
        }

        // portrait moods: the face they say this line with (a resident's name is their own; a mood keeps the name)
        int face = _next_name ? _next_speaker : faces::face_for(_next_speaker, bn::string_view(_rows[0]));

        if(bn::optional<bn::sprite_ptr> f = faces::item(face).create_sprite_optional(X + 4 + 16 - 120, Y + 4 + 16 - 80))
        {
            f->set_bg_priority(0);
            f->set_z_order(1);
            _tag.push_back(bn::move(*f));
        }

        _text.generate_top_left(X + 40, Y + 12, _next_name ? _next_name : faces::NAMES[_next_speaker], _tag);
    }

    _next_speaker = -1;
    _next_name = nullptr;
    _card.hide();

    if(_open && _next_card >= 0)
    {
        _card.show(_next_card, _next_card_phase);
    }

    _next_card = -1;
    _start_page();
}

void dialog::show_line(const bn::string_view& line)
{
    _begin();
    _ask = false;
    _add_line(line);
    _show();
    _hold = true;
}

void dialog::say(std::initializer_list<bn::string_view> lines)
{
    _begin();
    _ask = false;

    for(const bn::string_view& line : lines)
    {
        _add_line(line);
    }

    _show();
}

void dialog::say(const char* const* lines, int count, bool ask)
{
    _begin();
    _ask = ask;

    for(int i = 0; i < count; ++i)
    {
        _add_line(lines[i]);
    }

    _show();
}

void dialog::say_views(const bn::string_view* lines, int count, bool ask)
{
    _begin();
    _ask = ask;

    for(int i = 0; i < count; ++i)
    {
        _add_line(lines[i]);
    }

    _show();
}

void dialog::_show_choice(bool show)
{
    _choosing = show;
    if(show && ! _choice_box)
    {
        _choice_box = bn::sprite_items::choice_box.create_sprite(CHOICE_LEFT + 32 - 120, CHOICE_TOP + 32 - 80);
        _choice_box->set_bg_priority(0);
        _choice_box->set_z_order(1);
    }
    else if(! show)
    {
        _choice_box.reset();
    }

    _cursor.set_visible(show);
    _choice_text.clear();

    if(show)
    {
        _text.generate_top_left(CHOICE_TEXT_LEFT, CHOICE_ROW_TOP[0], "YES", _choice_text);
        _text.generate_top_left(CHOICE_TEXT_LEFT, CHOICE_ROW_TOP[1], "NO", _choice_text);
    }
}

void dialog::_close()
{
    _open = false;
    _box.set_visible(false);
    _tag.clear();
    _card.hide();
    _show_choice(false);
    _start_page();
}

void dialog::_start_page()
{
    _shown = 0;
    _ticks = 0;
    _bob = 0;
    _page_letters = 0;
    _kept_rows = 0;
    _kept_sprites = 0;
    _more.set_visible(false);

    if(! _open)
    {
        _sprites.clear();
        return;
    }

    int first = _page_starts[_page];
    int end = _page + 1 < _page_starts.size() ? _page_starts[_page + 1] : _rows.size();

    for(int r = first; r < end && r < first + ROWS_PER_PAGE; ++r)
    {
        _page_letters += letters(_rows[r]);
    }

    _line_sounds();
    _render();
}

// typeText(): the story's sounds play when their line comes up (lineSound)
void dialog::_line_sounds()
{
    int first = _page_starts[_page];

    for(int l = 0; l < _line_starts.size(); ++l)
    {
        if(_line_starts[l] == first)
        {
            int end = l + 1 < _line_starts.size() ? _line_starts[l + 1] : _rows.size();
            bn::string<192> text;   // the words that make sounds come early: a little is enough

            for(int r = first; r < end && text.size() + 65 <= text.max_size(); ++r)
            {
                if(r > first)
                {
                    text.push_back(' ');
                }

                text.append(_rows[r]);
            }

            sound::line_sounds(text);
        }
    }
}

// letters typed: one soft blip every third letter that isn't a space (typeText)
void dialog::_type_to(int target)
{
    if(target == _shown)
    {
        return;
    }

    int first = _page_starts[_page];
    int end = _page + 1 < _page_starts.size() ? _page_starts[_page + 1] : _rows.size();

    for(int i = _shown + 1; i <= target; ++i)
    {
        if(i % 3 == 1)
        {
            int k = i - 1;

            for(int r = first; r < end; ++r)
            {
                if(k < letters(_rows[r]))
                {
                    if(_rows[r][k] != ' ')
                    {
                        sound::text_blip();
                    }

                    break;
                }

                k -= letters(_rows[r]);
            }
        }
    }

    _shown = target;
    _render();
}

void dialog::_render()
{
    // rows already typed out keep their sprites; only the row being typed is made again
    while(_sprites.size() > _kept_sprites)
    {
        _sprites.pop_back();
    }

    int first = _page_starts[_page];
    int end = _page + 1 < _page_starts.size() ? _page_starts[_page + 1] : _rows.size();
    int left = _shown;

    for(int r = first; r < first + _kept_rows; ++r)
    {
        left -= letters(_rows[r]);
    }

    for(int r = first + _kept_rows; r < end && r < first + ROWS_PER_PAGE && left > 0; ++r)
    {
        const bn::string<64>& row = _rows[r];
        int n = bn::min(left, letters(row));
        left -= n;

        bn::string<64> part(row.data(), n);
        _text.generate_top_left(TEXT_LEFT, TEXT_TOP + (r - first) * ROW_HEIGHT, part, _sprites);   // screen pixels

        if(n == letters(row) && r == first + _kept_rows)
        {
            ++_kept_rows;
            _kept_sprites = _sprites.size();
        }
    }
}

void dialog::update()
{
    if(! _open)
    {
        return;
    }

    bool typing = _shown < _page_letters;
    bool last = _page + 1 >= _page_starts.size();

    if(_choosing)
    {
        if(input::up_pressed() || input::down_pressed())
        {
            _yes = ! _yes;
            sound::play(sound::fx::SFX_MOVE);
        }
        else if(input::a_pressed() || input::b_pressed())
        {
            _answer = input::a_pressed() && _yes;
            _close();
            return;
        }

        _cursor.set_position(CHOICE_TEXT_LEFT - 10 + 4 - 120, CHOICE_ROW_TOP[_yes ? 0 : 1] + 4 + 4 - 80);
        return;
    }

    if(_hold)
    {
        if(typing)
        {
            ++_ticks;
            int target = bn::min(_ticks * letters_per_7_frames() / 7, _page_letters);

            _type_to(target);
        }

        return;
    }

    // the press that opened the box doesn't also skip its first page's typing
    bool fresh = typing && _page == 0 && _ticks == 0;

    if(! fresh && (input::a_pressed() || input::b_pressed()))
    {
        if(typing)
        {
            _shown = _page_letters;
            _render();
        }
        else if(! last)
        {
            ++_page;
            _start_page();
        }
        else if(_ask)
        {
            // a press the moment the question finishes typing: show YES / NO (it doesn't answer NO by itself)
            _yes = true;
            _show_choice(true);
            _cursor.set_position(CHOICE_TEXT_LEFT - 10 + 4 - 120, CHOICE_ROW_TOP[0] + 4 + 4 - 80);
        }
        else
        {
            _close();
        }

        return;
    }

    if(typing)
    {
        ++_ticks;
        int target = bn::min(_ticks * letters_per_7_frames() / 7, _page_letters);

        _type_to(target);
    }
    else if(last && _ask)
    {
        _yes = true;
        _show_choice(true);
        _cursor.set_position(CHOICE_TEXT_LEFT - 10 + 4 - 120, CHOICE_ROW_TOP[0] + 4 + 4 - 80);
    }
    else
    {
        _more.set_visible(true);
        _more.set_tiles(bn::sprite_items::dialog_more.tiles_item(), (_bob++ / BOB_FRAMES) & 1);
    }
}
