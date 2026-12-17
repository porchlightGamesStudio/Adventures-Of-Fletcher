#pragma once

// The buttons, read once per frame. Normal builds read the keypad. Test builds (USERFLAGS=-DTEST_INPUT)
// play a fixed script instead, so a whole stretch of the game can run by itself and be captured.
//
// Script tokens, separated by spaces:
//   U48 D16 L16 R16   hold a direction for that many frames (16 frames = one walking step)
//   B                 the next direction token runs (holds B too)
//   A                 press A once (one frame down, one up); X presses B once, S presses START once,
//                     E presses SELECT once
//   T                 talk through: press A every 8 frames until the game is idle (no dialog, no story running)
//   W30               wait 30 frames

namespace input
{
    void update();

    // test builds: main.cpp says whether anything is running (dialog, story, fade)
    void set_busy(bool busy);

    [[nodiscard]] bool a_pressed();
    [[nodiscard]] bool b_pressed();
    [[nodiscard]] bool b_held();
    [[nodiscard]] bool up_pressed();
    [[nodiscard]] bool down_pressed();
    [[nodiscard]] bool left_pressed();
    [[nodiscard]] bool right_pressed();
    [[nodiscard]] bool start_pressed();
    [[nodiscard]] bool select_pressed();
    [[nodiscard]] bool up_held();
    [[nodiscard]] bool down_held();
    [[nodiscard]] bool left_held();
    [[nodiscard]] bool right_held();
}
