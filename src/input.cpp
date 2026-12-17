#include "input.h"

#include "bn_keypad.h"

#ifndef TEST_INPUT

namespace input
{
    void update() {}
    void set_busy(bool) {}
    bool a_pressed() { return bn::keypad::a_pressed(); }
    bool b_pressed() { return bn::keypad::b_pressed(); }
    bool b_held() { return bn::keypad::b_held(); }
    bool up_pressed() { return bn::keypad::up_pressed(); }
    bool down_pressed() { return bn::keypad::down_pressed(); }
    bool left_pressed() { return bn::keypad::left_pressed(); }
    bool right_pressed() { return bn::keypad::right_pressed(); }
    bool start_pressed() { return bn::keypad::start_pressed(); }
    bool select_pressed() { return bn::keypad::select_pressed(); }
    bool up_held() { return bn::keypad::up_held(); }
    bool down_held() { return bn::keypad::down_held(); }
    bool left_held() { return bn::keypad::left_held(); }
    bool right_held() { return bn::keypad::right_held(); }
}

#else

#include "test_script.h"

namespace
{
    enum key { K_A = 1, K_B = 2, K_UP = 4, K_DOWN = 8, K_LEFT = 16, K_RIGHT = 32, K_START = 64, K_SELECT = 128 };

    const char* cursor = TEST_SCRIPT;
    int held = 0, prev = 0;
    int left = 0;          // frames left on the current token
    int dir_keys = 0;      // keys held for it
    bool talking = false;
    int talk_clock = 0, idle_frames = 0;
    bool busy = false;
    bool run_next = false;

    int read_number()
    {
        int n = 0;

        while(*cursor >= '0' && *cursor <= '9')
        {
            n = n * 10 + (*cursor++ - '0');
        }

        return n;
    }

    void next_token()
    {
        while(*cursor == ' ')
        {
            ++cursor;
        }

        dir_keys = 0;
        talking = false;

        switch(char c = *cursor)
        {

        case 0:
            left = 1 << 30;   // done: idle forever
            return;

        case 'A':
            ++cursor;
            dir_keys = K_A;
            left = 2;          // down one frame, up one frame (see update)
            return;

        case 'S':
            ++cursor;
            dir_keys = K_START;
            left = 2;
            return;

        case 'E':
            ++cursor;
            dir_keys = K_SELECT;
            left = 2;
            return;

        case 'X':
            ++cursor;
            dir_keys = K_B;
            left = 2;
            return;

        case 'B':
            ++cursor;
            run_next = true;
            left = 0;
            return;

        case 'T':
            ++cursor;
            talking = true;
            talk_clock = 0;
            idle_frames = 0;
            left = 1 << 30;
            return;

        case 'W':
            ++cursor;
            left = read_number();
            return;

        default:
            ++cursor;
            dir_keys = c == 'U' ? K_UP : c == 'D' ? K_DOWN : c == 'L' ? K_LEFT : K_RIGHT;
            if(run_next)
            {
                dir_keys |= K_B;
                run_next = false;
            }
            left = read_number();
            return;
        }
    }
}

namespace input
{
    void update()
    {
        prev = held;
        held = 0;

        while(left <= 0)
        {
            next_token();
        }

        if(talking)
        {
            if(busy)
            {
                idle_frames = 0;
                held = (++talk_clock % 8) == 0 ? K_A : 0;
            }
            else if(++idle_frames > 4)
            {
                left = 0;
            }

            return;
        }

        if(dir_keys == K_A || dir_keys == K_START || dir_keys == K_B || dir_keys == K_SELECT)
        {
            held = left == 2 ? dir_keys : 0;
        }
        else
        {
            held = dir_keys;
        }

        --left;
    }

    void set_busy(bool b)
    {
        busy = b;
    }

    bool a_pressed() { return (held & K_A) && ! (prev & K_A); }
    bool b_pressed() { return (held & K_B) && ! (prev & K_B); }
    bool b_held() { return held & K_B; }
    bool up_pressed() { return (held & K_UP) && ! (prev & K_UP); }
    bool down_pressed() { return (held & K_DOWN) && ! (prev & K_DOWN); }
    bool left_pressed() { return (held & K_LEFT) && ! (prev & K_LEFT); }
    bool right_pressed() { return (held & K_RIGHT) && ! (prev & K_RIGHT); }
    bool start_pressed() { return (held & K_START) && ! (prev & K_START); }
    bool select_pressed() { return (held & K_SELECT) && ! (prev & K_SELECT); }
    bool up_held() { return held & K_UP; }
    bool down_held() { return held & K_DOWN; }
    bool left_held() { return held & K_LEFT; }
    bool right_held() { return held & K_RIGHT; }
}

#endif
