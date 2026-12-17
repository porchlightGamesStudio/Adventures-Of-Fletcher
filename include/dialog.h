#pragma once

// The web game's dialog box (say() / typeText() in engine.js): a cream box with a double blue border at the
// bottom of the screen, text typed out at 24 ms a letter, and a red bobbing arrow when a page is done.
// A or B finishes the typing, then moves to the next page; after the last page the box closes.

#include "bn_regular_bg_ptr.h"
#include "bn_sprite_ptr.h"
#include "bn_sprite_palette_ptr.h"
#include "bn_optional.h"
#include "mon_card.h"
#include "bn_sprite_text_generator.h"
#include "bn_string.h"
#include "bn_vector.h"
#include "bn_string_view.h"

class dialog
{

public:
    dialog();

    // Show these lines, one after another (each wraps onto as many 2-line pages as it needs).
    void say(std::initializer_list<bn::string_view> lines);

    // Same, from an array of lines (the room examine texts). With ask, the last line offers YES / NO
    // (the web game's say(lines, { ask })): up/down picks, A answers, B answers NO. See answer().
    void say(const char* const* lines, int count, bool ask = false);

    // Same, from string views (the story's lines).
    void say_views(const bn::string_view* lines, int count, bool ask = false);

    // The next say() shows who's talking (faces::id) in a tag over the box, until it closes (-1: nobody)
    // the next line's speaker (a faces::id), and a name for one whose face isn't theirs alone (the neighbors)
    void set_speaker(int who, const char* name = nullptr)
    {
        _next_name = name;
        _next_speaker = who;
    }

    // The next say() shows a critter's card over the box until it closes (opts.sprite), in this look (phase)
    void set_card(int species, int phase = 0)
    {
        _next_card = species;
        _next_card_phase = phase;
    }

    // The last YES / NO answer.
    [[nodiscard]] bool answer() const
    {
        return _answer;
    }

    [[nodiscard]] bool open() const
    {
        return _open;
    }

    // A line that stays up by itself, with no arrow and no button to close it (battle.js showLine): it types
    // out, and hide() takes it away.
    void show_line(const bn::string_view& line);
    void hide()
    {
        _close();
    }

    // The page has finished typing.
    [[nodiscard]] bool typed() const
    {
        return _shown >= _page_letters;
    }

    // Call every frame while open().
    void update();

private:
    static constexpr int MAX_ROWS = 16;
    static constexpr int MAX_SPRITES = 32;

    bn::sprite_text_generator _text;
    bn::sprite_palette_ptr _ink;                  // held for the whole game, so a talk can always get its text palette
    bn::regular_bg_ptr _box;
    bn::sprite_ptr _more;
    bn::optional<bn::sprite_ptr> _choice_box;     // the YES / NO box (64x64): only while asking
    bn::sprite_ptr _cursor;
    bn::vector<bn::sprite_ptr, 4> _choice_text;
    bn::vector<bn::sprite_ptr, MAX_SPRITES> _sprites;
    int _kept_rows = 0;      // rows of this page already typed out in full: their sprites stay put
    int _kept_sprites = 0;   // how many of _sprites they use
    bn::vector<bn::sprite_ptr, 8> _tag;           // the speaker's tag: its panel, face and name
    int _next_speaker = -1;
    const char* _next_name = nullptr;
    mon_card _card;
    int _next_card = -1;
    int _next_card_phase = 0;

    bn::vector<bn::string<64>, MAX_ROWS> _rows;   // wrapped rows of all lines
    bn::vector<int, MAX_ROWS> _page_starts;       // first row of each page
    bn::vector<int, MAX_ROWS> _line_starts;       // first row of each line
    int _page = 0;
    int _shown = 0;          // letters typed so far on this page
    int _page_letters = 0;
    int _ticks = 0;
    int _bob = 0;
    bool _open = false;
    bool _ask = false;
    bool _hold = false;
    bool _choosing = false;
    bool _yes = true;
    bool _answer = false;

    void _wrap(const bn::string_view& line);
    void _add_line(const bn::string_view& line);
    void _begin();
    void _show();
    void _close();
    void _show_choice(bool show);
    void _start_page();
    void _render();
    void _type_to(int target);
    void _line_sounds();
};
